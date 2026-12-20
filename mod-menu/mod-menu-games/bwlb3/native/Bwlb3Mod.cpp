// ============================================================================
//  保卫萝卜3 6.4.1 (com.feiyu.carrot3.m4399 4399渠道) — 星光版私有 native hook
//  libbwlb3_hook.so：四项功能（百倍伤害 / 萝卜无敌 / 无限金币 / 全屏攻击）
//  挂点 RVA 来自官方原版 libgame.so（sha256 a216380d…，与斌哥 m4399 包内字节一致）：
//    slot1 百倍伤害 0x864cc8；slot2 萝卜无敌 0xaaf2c0 / 0xaaef58 / 0xaafe18；
//    slot3 无限金币（tick）0x10ca674；slot4 全屏攻击 0xa68704；
//    辅助：0x760fa0（任一功能开时跳过反作弊）、0xaf4a70、0xaf49e0（无 slot，恒返 0x8000）。
//  说明：0xaadfe4（WB slot3 的事件型 +50000 金币入口）未单独移植；
//        tick 入口每 180 次调用把 userCopper 抬到 9,999,999，覆盖无限金币。
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "dobby.h"

#define BWLB3_LOG "Bwlb3"
#define TPL_LOG "[Bwlb3]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, BWLB3_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, BWLB3_LOG, __VA_ARGS__)

static const char* kTargetLib = "libgame.so";

static std::atomic<int>  g_dmg{1};      // 1 = 关闭（1 倍），2..100 = 倍率
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_gold{false};
static std::atomic<bool> g_range{false};
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_hooksInstalled{false};
static std::mutex g_installMutex;
static std::atomic<int> g_goldTicks{0};
static std::atomic<bool> g_goldLogged{false};

// ---- 运行期函数指针 ----
typedef int  (*subhp_fn)(void*, void*, int, int, int, int, int);
typedef void (*invhit_fn)(void*, void*);
typedef void (*invsup_fn)(void*, int);
typedef int  (*range_fn)(void*, void*, int);
typedef void (*tick_fn)(void*, void*);
typedef void (*anti_fn)(void*, void*);
typedef int  (*aux9_fn)(void*);
typedef int  (*aux10_fn)();
static subhp_fn   g_origSubhp = nullptr;
static invhit_fn  g_origInvA = nullptr;
static invhit_fn  g_origInvB = nullptr;
static invsup_fn  g_origInvC = nullptr;
static range_fn   g_origRange = nullptr;
static tick_fn    g_origGoldTick = nullptr;
static anti_fn    g_origAnti = nullptr;
static aux9_fn    g_origAux9 = nullptr;
static aux10_fn   g_origAux10 = nullptr;

// ---- libgame 内部 helper（同一次 dump 的 ctx 槽映射） ----
typedef void (*encode_fn)(void*, int*);
typedef void (*clean_fn)(void*, void*);
typedef void (*remove_fn)(void*);
typedef int  (*get_i_fn)(void*);
typedef void (*set_i_fn)(void*, int);
static encode_fn   g_encode = nullptr;
static clean_fn    g_clean = nullptr;
static remove_fn   g_remove = nullptr;
static get_i_fn    g_getCopper = nullptr;
static set_i_fn    g_setCopper = nullptr;
static get_i_fn    g_getStone = nullptr;
static get_i_fn    g_getStoneSub = nullptr;
static set_i_fn    g_setStoneAdd = nullptr;

// ---- /proc/self/maps: 文件偏移 -> 运行期 VA ----
static void* FileOffToVa(const char* lib, uintptr_t rva) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;
    char line[768];
    void* best = nullptr;
    int bestRank = -1;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, lib)) continue;
        unsigned long s = 0, e = 0, off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &off) != 4) continue;
        if (e <= s) continue;
        uintptr_t span = (uintptr_t)(e - s);
        if (rva < (uintptr_t)off || rva >= (uintptr_t)off + span) continue;
        int rank = std::strchr(perm, 'x') ? 2 : 1;
        if (rank > bestRank) {
            bestRank = rank;
            best = reinterpret_cast<void*>(s + (rva - (uintptr_t)off));
        }
    }
    std::fclose(fp);
    return best;
}

static bool isLibraryLoaded(const char* lib) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[768];
    bool found = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strstr(line, lib)) { found = true; break; }
    }
    std::fclose(fp);
    return found;
}

static bool InstallOne(const char* tag, uintptr_t rva, uint32_t w0, uint32_t w1, uint32_t w2, void* hook, void** orig) {
    void* va = FileOffToVa(kTargetLib, rva);
    if (!va) { LOGW(TPL_LOG " %s rva 0x%lx not mapped", tag, (unsigned long)rva); return false; }
    uint32_t* p = reinterpret_cast<uint32_t*>(va);
    if (p[0] != w0 || p[1] != w1 || p[2] != w2) {
        LOGW(TPL_LOG " %s prologue drift @rva 0x%lx got=%08X/%08X/%08X want=%08X/%08X/%08X",
             tag, (unsigned long)rva, p[0], p[1], p[2], w0, w1, w2);
        return false;
    }
    int rc = DobbyHook(va, hook, orig);
    if (rc != 0) { LOGW(TPL_LOG " %s DobbyHook rc=%d", tag, rc); return false; }
    LOGI(TPL_LOG " %s hooked @rva 0x%lx va=%p", tag, (unsigned long)rva, va);
    return true;
}

static bool AnyFeatureOn() {
    return g_dmg.load() > 1 || g_inv.load() || g_gold.load() || g_range.load();
}

// ---- 百倍伤害：0x864cc8 / slot1 ----
// WB handler 把 arg1 指向的加密 32 位值解出，乘 slot1 值（2..100），再经 libgame 的
// 0x554aa0 重新封装成栈上 wrapper 传给 orig。这里只保留 dmg>1 的生效分支。
static int Hook_subhp(void* a0, void* a1, int a2, int a3, int a4, int a5, int a6) {
    int dmg = g_dmg.load();
    if (dmg > 1 && a1 && g_encode) {
        uint8_t* p = reinterpret_cast<uint8_t*>(a1);
        uint8_t idx = p[0x20];
        uint8_t key = p[0x21];
        if (idx <= 7) {
            uint32_t raw = *reinterpret_cast<const uint32_t*>(p + idx * 4);
            uint32_t val = raw ^ (static_cast<uint32_t>(key) * 0x01010101u);
            if (val != 0) {
                uint64_t prod = static_cast<uint64_t>(val) * static_cast<uint64_t>(dmg);
                if (prod > 100000000ull) prod = 100000000ull;
                int nv = static_cast<int>(prod);
                alignas(16) uint8_t wrapper[0x30] = {0};
                g_encode(wrapper, &nv);
                if (g_origSubhp) return g_origSubhp(a0, wrapper, a2, a3, a4, a5, a6);
                return 0;
            }
        }
    }
    return g_origSubhp ? g_origSubhp(a0, a1, a2, a3, a4, a5, a6) : 0;
}

// ---- 萝卜无敌：slot2 的两个 hit 入口 + 一个抑制入口 ----
static void InvHitImpl(void* a, void* b, invhit_fn orig) {
    if (g_inv.load()) {
        if (!a || !b) return;
        uint8_t flag = *reinterpret_cast<uint8_t*>(reinterpret_cast<char*>(a) + 0x809);
        *reinterpret_cast<uint8_t*>(reinterpret_cast<char*>(b) + 0x4bd) = 1;
        if (flag == 0 && g_clean && g_remove) {
            g_clean(a, b);
            g_remove(b);
        }
        return;
    }
    if (orig) orig(a, b);
}

static void Hook_inv_hit_a(void* a, void* b) { InvHitImpl(a, b, g_origInvA); }
static void Hook_inv_hit_b(void* a, void* b) { InvHitImpl(a, b, g_origInvB); }

static void Hook_inv_sup(void* a, int b) {
    if (g_inv.load()) return;
    if (g_origInvC) g_origInvC(a, b);
}

// ---- 全屏攻击：0xa68704 / slot4 ----
static int Hook_range(void* a, void* b, int c) {
    int r = g_origRange ? g_origRange(a, b, c) : 0;
    if (g_range.load() && b) return 1;
    return r;
}

// ---- 无限金币：0x10ca674 / slot3 tick ----
static void Hook_gold_tick(void* a, void* b) {
    if (g_origGoldTick) g_origGoldTick(a, b);
    if (!g_gold.load()) { g_goldTicks.store(0); return; }
    int n = g_goldTicks.fetch_add(1) + 1;
    if (n < 180) return;
    g_goldTicks.store(0);
    int copper = -1, copperAfter = -1, stone = -1;
    if (g_getCopper && g_setCopper) {
        copper = g_getCopper(nullptr);
        if (copper <= 499999) { g_setCopper(nullptr, 9999999); copperAfter = 9999999; }
    }
    if (g_getStone && g_getStoneSub && g_setStoneAdd) {
        stone = g_getStone(nullptr);
        if (stone <= 49999) g_setStoneAdd(nullptr, g_getStoneSub(nullptr) + 999999);
    }
    if (!g_goldLogged.exchange(true)) {
        LOGI(TPL_LOG " gold tick top-up copper=%d -> %d stone=%d", copper, copperAfter, stone);
    }
}

// ---- 辅助：反作弊旁路（0x760fa0），任一功能生效时跳过原函数 ----
static void Hook_anti(void* a, void* b) {
    if (AnyFeatureOn()) return;
    if (g_origAnti) g_origAnti(a, b);
}

// ---- 辅助：0xaf4a70 清 [x0+0x18] 并返回 0x8000；0xaf49e0 恒返回 0x8000 ----
static int Hook_aux9(void* a) {
    if (a && reinterpret_cast<uintptr_t>(a) >= 0x10000) {
        *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(a) + 0x18) = 0;
    }
    return 0x8000;
}
static int Hook_aux10() { return 0x8000; }

static void ResolveHelpers() {
    if (!g_encode) g_encode = reinterpret_cast<encode_fn>(FileOffToVa(kTargetLib, 0x554aa0));
    if (!g_clean) g_clean = reinterpret_cast<clean_fn>(FileOffToVa(kTargetLib, 0xaa4960));
    if (!g_remove) g_remove = reinterpret_cast<remove_fn>(FileOffToVa(kTargetLib, 0x74a4dc));
    if (!g_getCopper) g_getCopper = reinterpret_cast<get_i_fn>(FileOffToVa(kTargetLib, 0xb9c4d0));
    if (!g_setCopper) g_setCopper = reinterpret_cast<set_i_fn>(FileOffToVa(kTargetLib, 0xb9c508));
    if (!g_getStone) g_getStone = reinterpret_cast<get_i_fn>(FileOffToVa(kTargetLib, 0xb98fe0));
    if (!g_getStoneSub) g_getStoneSub = reinterpret_cast<get_i_fn>(FileOffToVa(kTargetLib, 0xb9904c));
    if (!g_setStoneAdd) g_setStoneAdd = reinterpret_cast<set_i_fn>(FileOffToVa(kTargetLib, 0xb99074));
}

static void InstallAllHooks() {
    if (g_hooksInstalled.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_hooksInstalled.load()) return;
    ResolveHelpers();
    int ok = 0, total = 0;
    auto add = [&](const char* tag, uintptr_t rva, uint32_t w0, uint32_t w1, uint32_t w2, void* hook, void** orig) {
        ++total;
        if (InstallOne(tag, rva, w0, w1, w2, hook, orig)) ++ok;
    };
    add("slot1_damage", 0x864cc8, 0xd10283ffu, 0xfd0023e8u, 0xf90027fbu, (void*)Hook_subhp, (void**)&g_origSubhp);
    add("slot2_hit_a", 0xaaf2c0, 0xd10483ffu, 0xa90c6ffcu, 0xa90d67fau, (void*)Hook_inv_hit_a, (void**)&g_origInvA);
    add("slot2_hit_b", 0xaaef58, 0xd10283ffu, 0xa9046ffcu, 0xa90567fau, (void*)Hook_inv_hit_b, (void**)&g_origInvB);
    add("slot2_sup", 0xaafe18, 0xd10243ffu, 0xa90467fau, 0xa9055ff8u, (void*)Hook_inv_sup, (void**)&g_origInvC);
    add("slot3_gold_tick", 0x10ca674, 0xa9bf7bfdu, 0x910003fdu, 0x97ff1c77u, (void*)Hook_gold_tick, (void**)&g_origGoldTick);
    add("slot4_range", 0xa68704, 0xd10243ffu, 0x6d032bebu, 0x6d0423e9u, (void*)Hook_range, (void**)&g_origRange);
    add("aux_anti", 0x760fa0, 0xd10203ffu, 0xa9026ffcu, 0xa90367fau, (void*)Hook_anti, (void**)&g_origAnti);
    add("aux_clear", 0xaf4a70, 0xd10103ffu, 0xa90157f6u, 0xa9024ff4u, (void*)Hook_aux9, (void**)&g_origAux9);
    add("aux_ret", 0xaf49e0, 0xa9be4ff4u, 0xa9017bfdu, 0x910043fdu, (void*)Hook_aux10, (void**)&g_origAux10);
    LOGI(TPL_LOG " install pass ok=%d/%d", ok, total);
    if (ok == total) g_hooksInstalled.store(true);
}

static void* WatchThread(void*) {
    while (!g_libReady.load()) {
        if (isLibraryLoaded(kTargetLib)) {
            g_libReady.store(true);
            LOGI(TPL_LOG " libgame mapped");
            break;
        }
        usleep(20000);
    }
    for (;;) {
        // 启动即装全部 hook（对齐斌哥包 10 个 hook 在模块加载时无条件安装）：
        // 不能等 AnyFeatureOn()——0xaf4a70/0xaf49e0 反篡改校验在开局加载阶段就执行，
        // 四项默认关闭时若未装辅助 hook，游戏会卡在加载阶段并于数秒后崩在 libgame 0x109218c。
        if (g_libReady.load() && !g_hooksInstalled.load()) InstallAllHooks();
        usleep(100000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    pthread_t th;
    if (pthread_create(&th, nullptr, WatchThread, nullptr) == 0) pthread_detach(th);
    LOGI(TPL_LOG " hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_bwlb3_Bwlb3Hooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint gold, jint range) {
    (void)env; (void)cls;
    int d = (int)dmg; if (d < 1) d = 1; if (d > 100) d = 100;
    g_dmg.store(d);
    bool goldNow = gold != 0;
    bool goldBefore = g_gold.exchange(goldNow);
    if (goldNow != goldBefore) g_goldTicks.store(0);
    g_inv.store(inv != 0);
    g_range.store(range != 0);
    LOGI(TPL_LOG " state dmg=%d inv=%d gold=%d range=%d", d, inv != 0 ? 1 : 0, goldNow ? 1 : 0, range != 0 ? 1 : 0);
    if (g_libReady.load() && !g_hooksInstalled.load()) InstallAllHooks();
}
