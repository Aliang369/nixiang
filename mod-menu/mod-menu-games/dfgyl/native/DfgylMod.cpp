// ============================================================================
// 东方归言录 6.6.0 (com.gg.touhoulw) — 星光版私有 native hook
// libdfgyl_hook.so：三项功能，按阶段1抓点实现；官方 libil2cpp.so 未改字节。
// 官方/斌哥 libil2cpp.so SHA-256:
//   57d1764d5b27ea8208331374a85bec44395cf23f3cfcefb4e70001c7e98c7aab
// H1 0x13C9CAC ApplyRapidMode(bool)     -> HookApplyRapidMode
// H2 0x13CB0BC Update()                  -> HookUpdate
// H3 0x184670C CalcAttackPowerRate(...)  -> HookCalcAttackPowerRate
// H4 0x1846D7C CalcDamage(...)           -> HookCalcDamage
// H5 0x1896244 Unit.set_nowHP(int)       -> HookSetNowHp
// H6 0x3195C38 Time.set_timeScale(float) -> HookSetTimeScale
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "dobby.h"

#define LOG_TAG "Dfgyl"
#define TPL_LOG "[Dfgyl]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

namespace {

constexpr uintptr_t kRvaApplyRapidMode = 0x13C9CAC;
constexpr uintptr_t kRvaUpdate = 0x13CB0BC;
constexpr uintptr_t kRvaCalcAttackPowerRate = 0x184670C;
constexpr uintptr_t kRvaCalcDamage = 0x1846D7C;
constexpr uintptr_t kRvaSetNowHp = 0x1896244;
constexpr uintptr_t kRvaSetTimeScale = 0x3195C38;

constexpr uint32_t kWordApplyRapidMode = 0xF81D0FF6u; // str x22,[sp,#-0x30]!
constexpr uint32_t kWordUpdate = 0xA9BE53F5u;          // stp x21,x20,[sp,#-0x20]!
constexpr uint32_t kWordCalcAttackPowerRate = 0xD10343FFu; // sub sp,sp,#0xd0
constexpr uint32_t kWordCalcDamage = 0xD10603FFu;       // sub sp,sp,#0x180
constexpr uint32_t kWordSetNowHp = 0xF81D0FF6u;         // str x22,[sp,#-0x30]!
constexpr uint32_t kWordSetTimeScale = 0xFC1E0FE8u;     // str d8,[sp,#-0x20]!

// 官方 libil2cpp 的 Unit 字段偏移（与抓点 ctx 一致）
constexpr size_t kUnitSideOffset = 0x168;
constexpr size_t kUnitMaxHpOffset = 0x68;
constexpr size_t kUnitNowHpOffset = 0x6C;
constexpr int kHpXorKey = 0x5efa5373;

const char* kLibName = "libil2cpp.so";

std::atomic<int> g_damage{1};       // 1 = 原伤害；2..100 = 倍率
std::atomic<int> g_speed{1};        // 1 = 1x；2..3 = 战斗加速倍率
std::atomic<bool> g_invincible{false};
std::atomic<float> g_cachedTimeScale{1.0f};
std::atomic<bool> g_hooksInstalled{false};
std::atomic<bool> g_seenApplyRapid{false};
std::atomic<bool> g_seenUpdate{false};
std::atomic<bool> g_seenCalcRate{false};
std::atomic<bool> g_seenCalcDamage{false};
std::atomic<bool> g_seenSetNowHp{false};
std::atomic<bool> g_seenSetTimeScale{false};
thread_local int t_damage_multiplier = 1;

typedef void (*ApplyRapidModeFn)(void*, bool);
typedef void (*UpdateFn)(void*);
typedef float (*CalcAttackPowerRateFn)(void*, void*, float, int, float, int, int, int, int, int, int, int);
typedef int (*CalcDamageFn)(void*, void*, void*, void*);
typedef void (*SetNowHpFn)(void*, int);
typedef void (*SetTimeScaleFn)(float);

ApplyRapidModeFn g_origApplyRapidMode = nullptr;
UpdateFn g_origUpdate = nullptr;
CalcAttackPowerRateFn g_origCalcAttackPowerRate = nullptr;
CalcDamageFn g_origCalcDamage = nullptr;
SetNowHpFn g_origSetNowHp = nullptr;
SetTimeScaleFn g_origSetTimeScale = nullptr;

static void* FindTarget(uintptr_t rva, uint32_t expectWord, const char* label) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;
    char line[1024];
    void* fallback = nullptr;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, kLibName)) continue;
        unsigned long start = 0, end = 0, off = 0;
        char perms[8] = {0};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &start, &end, perms, &off) != 4) continue;
        // Houdini 下 0x4000... 的低地址 ARM 映射才是实际执行副本；跳过 0x716... 镜像/临时映射。
        if (start >= 0x500000000000UL) continue;
        if (rva < (uintptr_t)off || rva >= (uintptr_t)off + ((uintptr_t)end - (uintptr_t)start)) continue;
        void* addr = (void*)((uintptr_t)start + (rva - (uintptr_t)off));
        uint32_t word = *(const uint32_t*)addr;
        if (!fallback) fallback = addr;
        if (word == expectWord) {
            std::fclose(fp);
            LOGI(TPL_LOG " target %s rva=0x%lx va=%p word=0x%08x", label, (unsigned long)rva, addr, word);
            return addr;
        }
    }
    std::fclose(fp);
    if (fallback) LOGW(TPL_LOG " target %s word mismatch at %p got=0x%08x expect=0x%08x", label, fallback, *(const uint32_t*)fallback, expectWord);
    return nullptr;
}

static void HookApplyRapidMode(void* self, bool mode) {
    if (!g_origApplyRapidMode) return;
    if (!g_seenApplyRapid.exchange(true)) LOGI(TPL_LOG " first-hit apply-rapid");
    g_origApplyRapidMode(self, mode);
    int speed = g_speed.load();
    if (speed > 1) {
        float f = (float)speed;
        g_cachedTimeScale.store(f);
        if (g_origSetTimeScale) g_origSetTimeScale(f);
    }
}

static void HookUpdate(void* self) {
    if (!g_origUpdate) return;
    if (!g_seenUpdate.exchange(true)) LOGI(TPL_LOG " first-hit update");
    g_origUpdate(self);
    int speed = g_speed.load();
    if (speed > 1) {
        float f = (float)speed;
        if (g_cachedTimeScale.load() != f) {
            g_cachedTimeScale.store(f);
            if (g_origSetTimeScale) g_origSetTimeScale(f);
        }
    } else if (g_cachedTimeScale.load() > 1.01f) {
        g_cachedTimeScale.store(1.0f);
        if (g_origSetTimeScale) g_origSetTimeScale(1.0f);
    }
}

static void HookSetTimeScale(float value) {
    if (!g_seenSetTimeScale.exchange(true)) LOGI(TPL_LOG " first-hit set-timescale");
    int speed = g_speed.load();
    if (value > 0.01f && speed > 1) value = (float)speed;
    g_cachedTimeScale.store(value);
    if (g_origSetTimeScale) g_origSetTimeScale(value);
}

static float HookCalcAttackPowerRate(void* self, void* btlunit, float atkpow, int atkrank, float defpow, int defrank,
        int atk2rnk, int def2rnk, int fieldAttackRate, int fieldDefenceRate, int atk1evr, int dev1evr) {
    if (!g_seenCalcRate.exchange(true)) LOGI(TPL_LOG " first-hit calc-rate");
    float r = g_origCalcAttackPowerRate ? g_origCalcAttackPowerRate(self, btlunit, atkpow, atkrank, defpow, defrank,
            atk2rnk, def2rnk, fieldAttackRate, fieldDefenceRate, atk1evr, dev1evr) : 0.0f;
    int mul = t_damage_multiplier;
    if (r > 0.0f && mul >= 2) {
        double v = (double)r * (double)mul;
        if (v > 1e30) v = 1e30;
        r = (float)v;
    }
    return r;
}

static int HookCalcDamage(void* self, void* btlbeh, void* exeunit, void* tarunit) {
    if (!g_seenCalcDamage.exchange(true)) LOGI(TPL_LOG " first-hit calc-damage");
    int dmg = g_damage.load();
    if (dmg < 1) dmg = 1;
    if (dmg > 100) dmg = 100;
    int tarSide = tarunit ? *(int*)((char*)tarunit + kUnitSideOffset) : -1;
    if (g_invincible.load() && tarunit && tarSide == 0) return 0;
    int exeSide = exeunit ? *(int*)((char*)exeunit + kUnitSideOffset) : -1;
    int mul = 1;
    if (dmg > 1 && exeunit && exeSide == 0 && tarunit && tarSide > 0) mul = dmg;
    int prev = t_damage_multiplier;
    t_damage_multiplier = mul;
    int r = g_origCalcDamage ? g_origCalcDamage(self, btlbeh, exeunit, tarunit) : 0;
    t_damage_multiplier = prev;
    return r;
}

static void HookSetNowHp(void* self, int value) {
    if (!g_seenSetNowHp.exchange(true)) LOGI(TPL_LOG " first-hit set-nowhp");
    if (self && g_invincible.load()) {
        int side = *(int*)((char*)self + kUnitSideOffset);
        if (side == 0) {
            int cur = (*(int*)((char*)self + kUnitNowHpOffset)) ^ kHpXorKey;
            if (cur >= 0 && cur > value) {
                int maxhp = (*(int*)((char*)self + kUnitMaxHpOffset)) ^ kHpXorKey;
                value = maxhp > 0 ? maxhp : cur;
            }
        }
    }
    if (g_origSetNowHp) g_origSetNowHp(self, value);
}

static void* InstallThread(void*) {
    for (int i = 0; i < 600; ++i) {
        if (FindTarget(kRvaCalcDamage, kWordCalcDamage, "calc-damage")) break;
        usleep(50000);
    }
    void* t1 = FindTarget(kRvaApplyRapidMode, kWordApplyRapidMode, "apply-rapid");
    void* t2 = FindTarget(kRvaUpdate, kWordUpdate, "update");
    void* t3 = FindTarget(kRvaCalcAttackPowerRate, kWordCalcAttackPowerRate, "calc-rate");
    void* t4 = FindTarget(kRvaCalcDamage, kWordCalcDamage, "calc-damage");
    void* t5 = FindTarget(kRvaSetNowHp, kWordSetNowHp, "set-nowhp");
    void* t6 = FindTarget(kRvaSetTimeScale, kWordSetTimeScale, "set-timescale");
    int rc1 = t1 ? DobbyHook(t1, reinterpret_cast<void*>(HookApplyRapidMode), reinterpret_cast<void**>(&g_origApplyRapidMode)) : -1;
    int rc2 = t2 ? DobbyHook(t2, reinterpret_cast<void*>(HookUpdate), reinterpret_cast<void**>(&g_origUpdate)) : -1;
    int rc3 = t3 ? DobbyHook(t3, reinterpret_cast<void*>(HookCalcAttackPowerRate), reinterpret_cast<void**>(&g_origCalcAttackPowerRate)) : -1;
    int rc4 = t4 ? DobbyHook(t4, reinterpret_cast<void*>(HookCalcDamage), reinterpret_cast<void**>(&g_origCalcDamage)) : -1;
    int rc5 = t5 ? DobbyHook(t5, reinterpret_cast<void*>(HookSetNowHp), reinterpret_cast<void**>(&g_origSetNowHp)) : -1;
    int rc6 = t6 ? DobbyHook(t6, reinterpret_cast<void*>(HookSetTimeScale), reinterpret_cast<void**>(&g_origSetTimeScale)) : -1;
    bool ok = g_origApplyRapidMode && g_origUpdate && g_origCalcAttackPowerRate && g_origCalcDamage && g_origSetNowHp && g_origSetTimeScale;
    g_hooksInstalled.store(ok);
    LOGI(TPL_LOG " hooks rc=%d,%d,%d,%d,%d,%d ready=%d", rc1, rc2, rc3, rc4, rc5, rc6, ok ? 1 : 0);
    return nullptr;
}

} // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    pthread_t th;
    if (pthread_create(&th, nullptr, InstallThread, nullptr) == 0) pthread_detach(th);
    LOGI(TPL_LOG " hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_dfgyl_DfgylHooks_nativeSync(JNIEnv* env, jclass cls, jint damage, jint speed, jint invincible) {
    (void)env; (void)cls;
    int d = (int)damage; if (d < 1) d = 1; if (d > 100) d = 100;
    int s = (int)speed; if (s < 1) s = 1; if (s > 3) s = 3;
    g_damage.store(d);
    g_speed.store(s);
    g_invincible.store(invincible != 0);
    LOGI(TPL_LOG " state dmg=%d speed=%d inv=%d", d, s, invincible != 0 ? 1 : 0);
}