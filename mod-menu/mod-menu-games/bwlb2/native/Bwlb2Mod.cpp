// ============================================================================
//  保卫萝卜2 5.2.8 (com.carrot.iceworld) — 星光版私有 native hook
//  libbwlb2_hook.so：四项功能（百倍伤害 / 萝卜无敌 / 无限金币 / 全屏攻击）
//  挂点 RVA 来自官方原版 libgame.so（sha256 c8cef89c…，与斌哥包内 libgame 字节一致）：
//    subhp 0x243d68 / hurt 0x386c70 / nativeRender 0x454bd4 / in_range 0x37d85c
//  仅此四个 12B 内联桩；字段与语义见 10_docs/保卫萝卜2/保卫萝卜2_5.2.8_斌哥抓点.md。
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

#define BWLB2_LOG "Bwlb2"
#define TPL_LOG "[Bwlb2]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, BWLB2_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, BWLB2_LOG, __VA_ARGS__)

static const char* kTargetLib = "libgame.so";

static std::atomic<int>  g_dmg{1};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_gold{false};
static std::atomic<bool> g_range{false};
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_hooksInstalled{false};
static std::mutex g_installMutex;

// ---- 运行期原函数指针 ----
typedef long long (*subhp_fn)(void*, void*, int, float);
typedef long long (*hurt_fn)(void*, void*);
typedef void (*render_fn)(void);
typedef int (*inrange_fn)(void*, void*, int);
static subhp_fn   g_origSubhp = nullptr;
static hurt_fn    g_origHurt = nullptr;
static render_fn  g_origRender = nullptr;
static inrange_fn g_origInRange = nullptr;

// ---- 无限金币/无敌使用的 libgame 辅助函数（地址来自原版 libgame.so） ----
typedef void* (*fn_ret_p)(void);
typedef unsigned int (*fn_u_p)(void*);
typedef void* (*fn_pp_i)(void*, int);
typedef void (*fn_v_p)(void*);
typedef long long (*fn_ll_pi)(void*, int);
typedef long long (*fn_ll_ppi)(void*, void*, int);
typedef unsigned long long (*fn_u64_p)(void*);
typedef unsigned long long (*fn_u64_pu64i)(void*, unsigned long long, int);
typedef void* (*fn_p_pu64)(void*, unsigned long long);
typedef long long (*fn_ll_pu64)(void*, unsigned long long);
static fn_ret_p       g_gmGet = nullptr;             // 0x2044cc
static fn_u_p         g_isPathSpecial = nullptr;     // 0x1fea1c
static fn_pp_i        g_pathAdvance = nullptr;       // 0x1fee6c
static fn_v_p         g_enemyCleanup = nullptr;      // 0x2005ac
static fn_ll_pi       g_gameEvent = nullptr;         // 0x204424
static fn_ll_ppi      g_enemyDetach = nullptr;       // 0x1f7338
static fn_ll_ppi      g_enemyFinish = nullptr;       // 0x203b70
static fn_u64_p       g_getResource1 = nullptr;      // 0x32f8e0
static fn_u64_pu64i   g_addResource1 = nullptr;      // 0x33613c
static fn_u64_p       g_getResource2 = nullptr;      // 0x20a2e0
static fn_p_pu64      g_addResource2 = nullptr;      // 0x207bc8
static fn_ll_pu64     g_showResource2 = nullptr;     // 0x22e4cc

static inline uint64_t Load64(const void* base, size_t off) {
    uint64_t v = 0;
    std::memcpy(&v, static_cast<const char*>(base) + off, sizeof(v));
    return v;
}
static inline void Store64(void* base, size_t off, uint64_t v) {
    std::memcpy(static_cast<char*>(base) + off, &v, sizeof(v));
}
static inline void* LoadPtr(void* base, size_t off) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>(Load64(base, off)));
}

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

static bool ReadU32(uintptr_t va, uint32_t* out) {
    if (!va) return false;
    *out = *reinterpret_cast<const volatile uint32_t*>(va);
    return true;
}

static bool InstallOne(const char* tag, uintptr_t rva, uint32_t expect, void* hook, void** orig) {
    void* va = FileOffToVa(kTargetLib, rva);
    if (!va) { LOGW(TPL_LOG " %s rva 0x%lx not mapped", tag, (unsigned long)rva); return false; }
    uint32_t got = 0;
    if (!ReadU32(reinterpret_cast<uintptr_t>(va), &got) || got != expect) {
        LOGW(TPL_LOG " %s prologue drift got=0x%08X want=0x%08X", tag, got, expect);
        return false;
    }
    int rc = DobbyHook(va, hook, orig);
    if (rc != 0) { LOGW(TPL_LOG " %s DobbyHook rc=%d", tag, rc); return false; }
    LOGI(TPL_LOG " %s hooked @rva 0x%lx va=%p", tag, (unsigned long)rva, va);
    return true;
}

// ---- 百倍伤害：sub_243D68(a1, a2, a3, float damage) ----
static long long Hook_subhp(void* a1, void* a2, int a3, float dmg) {
    int v = g_dmg.load();
    if (v > 1) {
        if (v > 100) v = 100;
        dmg = dmg * (float)v;
    }
    return g_origSubhp ? g_origSubhp(a1, a2, a3, dmg) : 0;
}

// ---- 全屏攻击：原函数是范围判定 sub_37D85C；存活目标直接返回 true ----
static int Hook_in_range(void* a1, void* a2, int a3) {
    if (g_range.load() && a2) {
        long long hp = static_cast<long long>(Load64(a2, 0x210));
        if (hp > 0) return 1;
    }
    return g_origInRange ? g_origInRange(a1, a2, a3) : 0;
}

// ---- 萝卜无敌：接管路径终点分支（不进入原函数的扣血/计数路径） ----
static long long Hook_invincible(void* a1, void* a2) {
    if (g_inv.load() && a2 && g_gmGet && g_isPathSpecial && g_pathAdvance &&
        g_enemyCleanup && g_gameEvent && g_enemyDetach && g_enemyFinish) {
        if (g_isPathSpecial(a2) == 0) {
            void* gm = g_gmGet();
            if (gm) {
                int idx = (int)Load64(gm, 0x10c);
                uint64_t saved = Load64(a2, 0x2b8);
                void* next = g_pathAdvance(a2, idx);
                if (next) {
                    Store64(a2, 0x2b8, saved);
                    return g_origHurt ? g_origHurt(a1, a2) : 0;
                }
                g_enemyCleanup(a2);
                g_gameEvent(gm, 17);
                if (LoadPtr(gm, 0x618) == a2) {
                    void* owner = LoadPtr(gm, 0x630);
                    if (owner) g_enemyDetach(owner, a2, 0);
                }
                Store64(gm, 0x618, 0);
                Store64(a2, 0x278, 0);
                return g_enemyFinish(gm, a2, 0);
            }
        }
    }
    return g_origHurt ? g_origHurt(a1, a2) : 0;
}

// ---- 无限金币：替代 nativeRender，先原函数再补资源 ----
static const uint64_t kResource1Cap = 99999ULL;
static const uint64_t kResource2Cap = 999999ULL;
static void GoldTick() {
    if (!g_gold.load() || !g_gmGet || !g_getResource1 || !g_addResource1 ||
        !g_getResource2 || !g_addResource2) return;
    void* gm = g_gmGet();
    if (!gm) return;

    // 第一组资源：gm+0x30 -> +0x5a0；getter/add 0x32f8e0 / 0x33613c
    void* res1 = LoadPtr(gm, 0x30);
    if (res1) {
        uint64_t cur = Load64(res1, 0x5a0);
        if (cur >= 1) {
            uint64_t v = g_getResource1(res1);
            if (v < kResource1Cap) g_addResource1(res1, kResource1Cap - v, 1);
        }
    }

    // 第二组资源：gm+0x588 - (gm+0x6f0) == (gm+0x6f8)+99 时才处理；
    // getter/add 0x20a2e0 / 0x207bc8；显示对象在 gm+0x628 -> +0x1e0。
    uint64_t a = Load64(gm, 0x588);
    uint64_t b = Load64(gm, 0x6f0);
    uint64_t c = Load64(gm, 0x6f8);
    if (b < 1 || a < b || (a - b) != (c + 99)) return;
    void* v54 = LoadPtr(gm, 0x628);
    if (!v54) return;
    void* v53 = LoadPtr(v54, 0x1e0);
    if (!v53) return;
    if (!LoadPtr(v53, 0)) return;
    if (!LoadPtr(v53, 0x1f0)) return;
    uint64_t v = g_getResource2(gm);
    if (v < kResource2Cap) {
        g_addResource2(gm, kResource2Cap - v);
        v = g_getResource2(gm);
        if (g_showResource2) g_showResource2(v53, v);
    }
}

static void Hook_render(void) {
    if (g_origRender) g_origRender();
    GoldTick();
}

static void ResolveHelpers() {
    g_gmGet = reinterpret_cast<fn_ret_p>(FileOffToVa(kTargetLib, 0x2044cc));
    g_isPathSpecial = reinterpret_cast<fn_u_p>(FileOffToVa(kTargetLib, 0x1fea1c));
    g_pathAdvance = reinterpret_cast<fn_pp_i>(FileOffToVa(kTargetLib, 0x1fee6c));
    g_enemyCleanup = reinterpret_cast<fn_v_p>(FileOffToVa(kTargetLib, 0x2005ac));
    g_gameEvent = reinterpret_cast<fn_ll_pi>(FileOffToVa(kTargetLib, 0x204424));
    g_enemyDetach = reinterpret_cast<fn_ll_ppi>(FileOffToVa(kTargetLib, 0x1f7338));
    g_enemyFinish = reinterpret_cast<fn_ll_ppi>(FileOffToVa(kTargetLib, 0x203b70));
    g_getResource1 = reinterpret_cast<fn_u64_p>(FileOffToVa(kTargetLib, 0x32f8e0));
    g_addResource1 = reinterpret_cast<fn_u64_pu64i>(FileOffToVa(kTargetLib, 0x33613c));
    g_getResource2 = reinterpret_cast<fn_u64_p>(FileOffToVa(kTargetLib, 0x20a2e0));
    g_addResource2 = reinterpret_cast<fn_p_pu64>(FileOffToVa(kTargetLib, 0x207bc8));
    g_showResource2 = reinterpret_cast<fn_ll_pu64>(FileOffToVa(kTargetLib, 0x22e4cc));
}

static bool AnyFeatureOn() {
    return g_dmg.load() > 1 || g_inv.load() || g_gold.load() || g_range.load();
}

static void InstallAllHooks() {
    if (g_hooksInstalled.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_hooksInstalled.load()) return;
    ResolveHelpers();
    int ok = 0, total = 0;
    auto add = [&](const char* tag, uintptr_t rva, uint32_t word, void* hook, void** orig) {
        ++total;
        if (InstallOne(tag, rva, word, hook, orig)) ++ok;
    };
    add("subhp", 0x243d68, 0xD10143FFu, (void*)Hook_subhp, (void**)&g_origSubhp);
    add("hurt", 0x386c70, 0xD10343FFu, (void*)Hook_invincible, (void**)&g_origHurt);
    add("render", 0x454bd4, 0xA9BF7BFDu, (void*)Hook_render, (void**)&g_origRender);
    add("in_range", 0x37d85c, 0xD10203FFu, (void*)Hook_in_range, (void**)&g_origInRange);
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
        if (g_libReady.load() && AnyFeatureOn() && !g_hooksInstalled.load()) {
            InstallAllHooks();
        }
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
Java_com_starry_magic_bwlb2_Bwlb2Hooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint gold, jint range) {
    (void)env; (void)cls;
    int d = (int)dmg; if (d < 1) d = 1; if (d > 100) d = 100;
    g_dmg.store(d);
    g_inv.store(inv != 0);
    g_gold.store(gold != 0);
    g_range.store(range != 0);
    LOGI(TPL_LOG " state dmg=%d inv=%d gold=%d range=%d", d, inv != 0 ? 1 : 0, gold != 0 ? 1 : 0, range != 0 ? 1 : 0);
    if (g_libReady.load() && AnyFeatureOn() && !g_hooksInstalled.load()) InstallAllHooks();
}