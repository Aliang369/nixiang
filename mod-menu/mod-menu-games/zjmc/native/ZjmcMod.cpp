/* 追迹迷城 1.0.20261221 / vc108501（TapTap）— zjmc 新菜单私有 native hook
 * RVA 来自官方包 Il2CppDumper（libil2cpp md5 172f29b4afbeafb750baecc0827bdba7，
 * global-metadata md5 47c6375ec87d1f3c4a1a71d0136b490b）。17 个目标按名重新命中，
 * verify_rva_zjmc.py 的起点/签名/形态验证 17/17 PASS。
 * 功能语义原样复刻旧 ZjmcMod：秒杀/无敌/全屏秒杀/无限技能/免广告。
 */
#include "ZjmcMod.h"

#include <android/log.h>
#include <jni.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <unistd.h>

#include "Dobby/dobby.h"

#define LOG_TAG "Zjmc"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "[Zjmc] " __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "[Zjmc] " __VA_ARGS__)

enum : uintptr_t {
    ELF_BIAS = 0x4000,
    RVA_BM_UPDATE              = 0x320778C,
    RVA_BM_GET_ALIVE           = 0x320BBC8,
    RVA_ATK_CAN_USE            = 0x324814C,
    RVA_ATK_CUR_SP             = 0x3248168,
    RVA_PARTNER_CAN_USE        = 0x32485A0,
    RVA_PARTNER_CUR_SP         = 0x32485D4,
    RVA_LP_CHECK_1             = 0x32C875C,
    RVA_LP_CHECK_2             = 0x32C8804,
    RVA_LP_CHECK_DODGE         = 0x32C8830,
    RVA_LP_PROCESS_DMG         = 0x32C8C48,
    RVA_LP_CHANGE_HP           = 0x32C8E48,
    RVA_LP_CHECK_ACTION        = 0x32C9F60,
    RVA_MONSTER_PROCESS_DMG    = 0x32CD3CC,
    RVA_MONSTER_CHANGE_HP      = 0x32CDF40,
    RVA_GET_FREE_SKIP_ADS      = 0x2F108D0,
    RVA_GET_FREE_SKIP_ADS_USED = 0x2F10A4C,
    RVA_USE_FREE_SKIP_ADS      = 0x2F10AE0,
};

static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_gameReady{false};
static std::atomic<bool> g_seckill{false};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_aoe{false};
static std::atomic<bool> g_nocd{false};
static std::atomic<bool> g_noad{false};
static std::atomic<bool> g_aoeReenter{false};
static std::atomic<bool> g_noAdHitLogged{false};

typedef float (*ChangeHP_t)(void* thiz, float hp, bool showText, void* method);
typedef bool (*BoolFn_t)(void* thiz, void* method);
typedef void (*Update_t)(void* thiz, void* method);
typedef void* (*GetList_t)(void* thiz, void* method);
typedef bool (*ProcessDmg_t)(void* thiz, void* attacker, void* resultData, void* method);
typedef int (*IntReturnFn_t)(void* thiz, void* method);
typedef void (*VoidFn_t)(void* thiz, void* method);

static ChangeHP_t g_origMonsterHp = nullptr;
static ChangeHP_t g_origPlayerHp = nullptr;
static Update_t g_origBmUpdate = nullptr;
static GetList_t g_getAlive = nullptr;
static ProcessDmg_t g_origMonsterPdh = nullptr;
static ProcessDmg_t g_origPlayerPdh = nullptr;
static BoolFn_t g_origAtkCan = nullptr;
static BoolFn_t g_origAtkSp = nullptr;
static BoolFn_t g_origPartnerCan = nullptr;
static BoolFn_t g_origPartnerSp = nullptr;
static BoolFn_t g_origLp1 = nullptr;
static BoolFn_t g_origLp2 = nullptr;
static BoolFn_t g_origLpDodge = nullptr;
static BoolFn_t g_origLpAction = nullptr;
static IntReturnFn_t g_origFreeSkipAds = nullptr;
static IntReturnFn_t g_origFreeSkipAdsUsed = nullptr;
static VoidFn_t g_origUseFreeSkipAds = nullptr;

static bool IsLibraryLoaded(const char* lib) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return false;
    char line[768];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, lib)) { found = true; break; }
    }
    fclose(fp);
    return found;
}

/** maps：file_off → VA。libil2cpp RX 可能分段，禁止 ELF base+RVA。 */
static void* FileOffToVa(const char* lib, uintptr_t fileOff) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return nullptr;
    char line[768];
    void* found = nullptr;
    while (fgets(line, sizeof(line), fp)) {
        if (!strstr(line, lib)) continue;
        unsigned long start = 0, end = 0, off = 0;
        char perm[8] = {0};
        if (sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &off) != 4) continue;
        if (!strchr(perm, 'x')) continue;
        if (end <= start) continue;
        if (fileOff >= off && fileOff < off + (end - start)) {
            found = (void*)(start + (fileOff - off));
            break;
        }
    }
    fclose(fp);
    return found;
}

static void* Abs(uintptr_t rva) {
    void* va = FileOffToVa("libil2cpp.so", rva - ELF_BIAS);
    if (va) return va;
    // Houdini/翻译层下 libil2cpp 只有 r--p 映射，没有 r-xp；按旧菜单 getAbsoluteAddress
    // 语义回退到最低映射基址 + RVA（RVA 即 ELF VA）。
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return nullptr;
    char line[768];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (!strstr(line, "libil2cpp.so")) continue;
        unsigned long start = strtoul(line, nullptr, 16);
        if (start && (base == 0 || start < base)) base = start;
    }
    fclose(fp);
    return base ? (void*)(base + rva) : nullptr;
}

static bool HookOne(const char* tag, uintptr_t rva, void* hook, void** orig, bool required) {
    void* addr = Abs(rva);
    if (!addr) {
        LOGE("%s resolve failed (0x%lX)", tag, (unsigned long)rva);
        return !required;
    }
    if (*orig) return true;
    if (DobbyHook(addr, hook, orig) != 0) {
        LOGE("DobbyHook %s failed @ %p", tag, addr);
        return !required;
    }
    LOGI("hooked %s @ %p (0x%lX)", tag, addr, (unsigned long)rva);
    return true;
}

static float Hooked_MonsterChangeHP(void* thiz, float hp, bool showText, void* method) {
    if (g_seckill.load() && hp < 0.f) hp = -999999.f;
    return g_origMonsterHp ? g_origMonsterHp(thiz, hp, showText, method) : hp;
}

static float Hooked_PlayerChangeHP(void* thiz, float hp, bool showText, void* method) {
    if (g_inv.load() && hp < 0.f) hp = 0.f;
    return g_origPlayerHp ? g_origPlayerHp(thiz, hp, showText, method) : hp;
}

static bool Hooked_MonsterPdh(void* thiz, void* attacker, void* resultData, void* method) {
    if (g_seckill.load() && g_origMonsterHp) {
        g_origMonsterHp(thiz, -999999.f, false, nullptr);
        return true;
    }
    return g_origMonsterPdh ? g_origMonsterPdh(thiz, attacker, resultData, method) : true;
}

static bool Hooked_PlayerPdh(void* thiz, void* attacker, void* resultData, void* method) {
    if (g_inv.load()) return false;
    return g_origPlayerPdh ? g_origPlayerPdh(thiz, attacker, resultData, method) : true;
}

static bool PassTrue(BoolFn_t orig, void* thiz, void* method) {
    if (g_nocd.load()) return true;
    return orig ? orig(thiz, method) : true;
}

static bool Hooked_AtkCan(void* thiz, void* method) { return PassTrue(g_origAtkCan, thiz, method); }
static bool Hooked_AtkSp(void* thiz, void* method) { return PassTrue(g_origAtkSp, thiz, method); }
static bool Hooked_PartnerCan(void* thiz, void* method) { return PassTrue(g_origPartnerCan, thiz, method); }
static bool Hooked_PartnerSp(void* thiz, void* method) { return PassTrue(g_origPartnerSp, thiz, method); }
static bool Hooked_Lp1(void* thiz, void* method) { return PassTrue(g_origLp1, thiz, method); }
static bool Hooked_Lp2(void* thiz, void* method) { return PassTrue(g_origLp2, thiz, method); }
static bool Hooked_LpDodge(void* thiz, void* method) { return PassTrue(g_origLpDodge, thiz, method); }
static bool Hooked_LpAction(void* thiz, void* method) { return PassTrue(g_origLpAction, thiz, method); }

static int Hooked_FreeSkipAdsUsed(void* thiz, void* method) {
    if (g_noad.load()) {
        if (!g_noAdHitLogged.exchange(true)) LOGI("no-ad bypass active");
        return 0;
    }
    return g_origFreeSkipAdsUsed ? g_origFreeSkipAdsUsed(thiz, method) : 0;
}

static void Hooked_UseFreeSkipAds(void* thiz, void* method) {
    if (g_noad.load()) return;
    if (g_origUseFreeSkipAds) g_origUseFreeSkipAds(thiz, method);
}

static int Hooked_FreeSkipAds(void* thiz, void* method) {
    if (g_noad.load()) return 3;
    return g_origFreeSkipAds ? g_origFreeSkipAds(thiz, method) : 0;
}

/** Il2Cpp List`1：_items@0x10, _size@0x18；Array max_length@0x18, data@0x20 */
static void AoeKillFromList(void* list) {
    if (!list || !g_origMonsterHp) return;
    void** items = *reinterpret_cast<void***>(reinterpret_cast<uintptr_t>(list) + 0x10);
    int32_t size = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(list) + 0x18);
    if (!items || size <= 0 || size > 512) return;
    void** vec = reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(items) + 0x20);
    for (int i = 0; i < size; i++) {
        void* mon = vec[i];
        if (!mon) continue;
        g_origMonsterHp(mon, -999999.f, false, nullptr);
    }
}

static void Hooked_BmUpdate(void* thiz, void* method) {
    if (g_aoe.load() && g_getAlive && g_origMonsterHp && !g_aoeReenter.load()) {
        g_aoeReenter.store(true);
        void* list = g_getAlive(thiz, nullptr);
        AoeKillFromList(list);
        g_aoeReenter.store(false);
    }
    if (g_origBmUpdate) g_origBmUpdate(thiz, method);
}

bool Zjmc_TryInit() {
    if (g_ready.load()) return true;
    if (!IsLibraryLoaded("libil2cpp.so")) return false;
    g_getAlive = reinterpret_cast<GetList_t>(Abs(RVA_BM_GET_ALIVE));
    bool ok = true;
    ok &= HookOne("Monster.ChangeHP", RVA_MONSTER_CHANGE_HP, (void*)Hooked_MonsterChangeHP, (void**)&g_origMonsterHp, true);
    ok &= HookOne("LocalPlayer.ChangeHP", RVA_LP_CHANGE_HP, (void*)Hooked_PlayerChangeHP, (void**)&g_origPlayerHp, true);
    ok &= HookOne("Monster.PDH", RVA_MONSTER_PROCESS_DMG, (void*)Hooked_MonsterPdh, (void**)&g_origMonsterPdh, true);
    ok &= HookOne("LocalPlayer.PDH", RVA_LP_PROCESS_DMG, (void*)Hooked_PlayerPdh, (void**)&g_origPlayerPdh, true);
    ok &= HookOne("BattleManager.FixedUpdate", RVA_BM_UPDATE, (void*)Hooked_BmUpdate, (void**)&g_origBmUpdate, true);
    ok &= HookOne("Atk.CanUse", RVA_ATK_CAN_USE, (void*)Hooked_AtkCan, (void**)&g_origAtkCan, true);
    ok &= HookOne("Atk.CurSp", RVA_ATK_CUR_SP, (void*)Hooked_AtkSp, (void**)&g_origAtkSp, true);
    ok &= HookOne("Partner.CanUse", RVA_PARTNER_CAN_USE, (void*)Hooked_PartnerCan, (void**)&g_origPartnerCan, true);
    ok &= HookOne("Partner.CurSp", RVA_PARTNER_CUR_SP, (void*)Hooked_PartnerSp, (void**)&g_origPartnerSp, true);
    ok &= HookOne("LP.Check1", RVA_LP_CHECK_1, (void*)Hooked_Lp1, (void**)&g_origLp1, true);
    ok &= HookOne("LP.Check2", RVA_LP_CHECK_2, (void*)Hooked_Lp2, (void**)&g_origLp2, true);
    HookOne("LP.Dodge", RVA_LP_CHECK_DODGE, (void*)Hooked_LpDodge, (void**)&g_origLpDodge, false);
    ok &= HookOne("LP.Action", RVA_LP_CHECK_ACTION, (void*)Hooked_LpAction, (void**)&g_origLpAction, true);
    HookOne("AT.GetFreeSkipAdsUsed", RVA_GET_FREE_SKIP_ADS_USED, (void*)Hooked_FreeSkipAdsUsed, (void**)&g_origFreeSkipAdsUsed, false);
    HookOne("AT.UseFreeSkipAds", RVA_USE_FREE_SKIP_ADS, (void*)Hooked_UseFreeSkipAds, (void**)&g_origUseFreeSkipAds, false);
    HookOne("AT.GetFreeSkipAds", RVA_GET_FREE_SKIP_ADS, (void*)Hooked_FreeSkipAds, (void**)&g_origFreeSkipAds, false);
    if (ok) {
        g_ready.store(true);
        LOGI("初始化成功");
    }
    return ok;
}

bool Zjmc_IsReady() { return g_ready.load(); }

void Zjmc_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case ZJMC_FEAT_SECKILL: g_seckill.store(enabled); break;
        case ZJMC_FEAT_INVINCIBLE: g_inv.store(enabled); break;
        case ZJMC_FEAT_AOE_KILL: g_aoe.store(enabled); break;
        case ZJMC_FEAT_NO_CD: g_nocd.store(enabled); break;
        case ZJMC_FEAT_NO_AD: g_noad.store(enabled); break;
        default: break;
    }
    LOGI("feat %d -> %d", featNum, enabled ? 1 : 0);
}

void Zjmc_OnValueChanged(int featNum, int value) {
    (void)featNum; (void)value;
}

void Zjmc_Tick(const bool* features) {
    if (!features) return;
    g_seckill.store(features[ZJMC_FEAT_SECKILL]);
    g_inv.store(features[ZJMC_FEAT_INVINCIBLE]);
    g_aoe.store(features[ZJMC_FEAT_AOE_KILL]);
    g_nocd.store(features[ZJMC_FEAT_NO_CD]);
    g_noad.store(features[ZJMC_FEAT_NO_AD]);
}

void Zjmc_ForceClear() {
    g_seckill.store(false);
    g_inv.store(false);
    g_aoe.store(false);
    g_nocd.store(false);
    g_noad.store(false);
    LOGI("ForceClear");
}

static void* InitThread(void*) {
    for (;;) {
        if (!g_ready.load() && g_gameReady.load() && IsLibraryLoaded("libil2cpp.so")) {
            if (Zjmc_TryInit()) break;
        }
        usleep(500000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    LOGI("hook so loaded");
    static std::atomic<bool> started{false};
    bool expected = false;
    if (started.compare_exchange_strong(expected, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, InitThread, nullptr) == 0) pthread_detach(th);
        else LOGE("init thread create failed");
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_zjmc_ZjmcHooks_nativeGameReady(JNIEnv* env, jclass cls) {
    (void)env; (void)cls;
    g_gameReady.store(true);
    LOGI("game activity resumed; waiting for IL2CPP runtime");
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_zjmc_ZjmcHooks_nativeSync(JNIEnv* env, jclass cls,
        jint seckill, jint invincible, jint aoe, jint infiniteSkill, jint noAd) {
    (void)env; (void)cls;
    static int prevS = -1, prevI = -1, prevA = -1, prevN = -1, prevD = -1;
    int s = seckill != 0 ? 1 : 0;
    int i = invincible != 0 ? 1 : 0;
    int a = aoe != 0 ? 1 : 0;
    int n = infiniteSkill != 0 ? 1 : 0;
    int d = noAd != 0 ? 1 : 0;
    if (s != prevS) { prevS = s; Zjmc_OnFeatureChanged(ZJMC_FEAT_SECKILL, s != 0); }
    if (i != prevI) { prevI = i; Zjmc_OnFeatureChanged(ZJMC_FEAT_INVINCIBLE, i != 0); }
    if (a != prevA) { prevA = a; Zjmc_OnFeatureChanged(ZJMC_FEAT_AOE_KILL, a != 0); }
    if (n != prevN) { prevN = n; Zjmc_OnFeatureChanged(ZJMC_FEAT_NO_CD, n != 0); }
    if (d != prevD) { prevD = d; Zjmc_OnFeatureChanged(ZJMC_FEAT_NO_AD, d != 0); }
    LOGI("sync seckill=%d inv=%d aoe=%d infiniteSkill=%d noAd=%d", s, i, a, n, d);
}
