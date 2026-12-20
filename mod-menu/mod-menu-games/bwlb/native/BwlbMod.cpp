// ============================================================================
//  保卫萝卜1 2.0.19 (com.carrot.carrotfantasy) — 星光版私有 native hook
//  libbwlb_hook.so：四项功能（百倍伤害 / 萝卜无敌 / 无限金币 / 全屏攻击）
//  挂点 RVA 来自官方原版 libgame.so（sha256 e997ec03…，与斌哥包内 libgame 字节一致）：
//    subhp 0x23aebc / hurt 0x2e4b20 / chk_money 0x227cd0 / get_money 0x227d90
//    render 0x384a88 / in_range 0x2dda20 / chk_dex 0x2e7340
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
#include <unordered_map>

#include "dobby.h"

#define BWLB_LOG "Bwlb"
#define TPL_LOG "[Bwlb]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, BWLB_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, BWLB_LOG, __VA_ARGS__)

static const char* kTargetLib = "libgame.so";

static std::atomic<int>  g_dmg{1};      // 1 = 关闭（1 倍），2..100 = 倍率
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_gold{false};
static std::atomic<bool> g_range{false};
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_hooksInstalled{false};
static std::atomic<bool> g_goldPetDone{false};
static std::mutex g_installMutex;

// ---- 运行期函数指针 ----
typedef void (*subhp_fn)(void*, void*, int, float);
typedef void (*hurt_fn)(void*, void*);
typedef int  (*money_fn)(void*);
typedef void (*render_fn)(void);
typedef int  (*inrange_fn)(void*, void*, int);
typedef int  (*chkdex_fn)(void*, void*, void*);
static subhp_fn   g_origSubhp = nullptr;
static hurt_fn    g_origHurt = nullptr;
static money_fn   g_origChkMoney = nullptr;
static money_fn   g_origGetMoney = nullptr;
static render_fn  g_origRender = nullptr;
static inrange_fn g_origInRange = nullptr;
static chkdex_fn  g_origChkDex = nullptr;

// 辅助函数（与斌哥 WBQuartz ctx+ec8..f08 相同指针）
typedef void* (*fn_ret_p)(void);
typedef void* (*fn_p_p)(void*);
typedef void  (*fn_v_p)(void*);
typedef void  (*fn_v_pp)(void*, void*);
typedef int   (*fn_i_p)(void*);
typedef void  (*fn_v_pi)(void*, int);
typedef void  (*fn_v_piiiiii)(void*, int, int, int, int, int, int);
static fn_ret_p     g_dmShared = nullptr;      // 0x225478
static fn_p_p       g_helper21ff64 = nullptr;   // 0x21ff64
static fn_v_p       g_creepClear = nullptr;     // 0x2215ec
static fn_v_pp      g_dmRmCreep = nullptr;      // 0x221bec
static fn_v_pi      g_addMystone = nullptr;     // 0x2eafc8
static fn_i_p       g_getMystone = nullptr;     // 0x2ea2e4
static fn_v_piiiiii g_petAdd = nullptr;         // 0x2a5720
static fn_v_p       g_saveAll = nullptr;        // 0x225a90

// ---- /proc/self/maps: 文件偏移 -> 运行期 VA ----
// 注意：雷电 x86_64+houdini 下 arm64 libgame.so 只有 r--p/rw-p（无 x 段）；
// 不能要求 x 权限，按 file offset 区间覆盖即可（x 只作多命中的排序偏好）。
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

// ---- 百倍伤害：hook subhp（0x23aebc） ----
static void Hook_subhp(void* self, void* other, int idx, float dmg) {
    int v = g_dmg.load();
    if (v > 1) {
        if (v > 100) v = 100;
        dmg = dmg * (float)v;
    }
    if (g_origSubhp) g_origSubhp(self, other, idx, dmg);
}

// ---- 全屏攻击：hook in_range（0x2dda20） ----
static std::mutex g_rangeMu;
static std::unordered_map<void*, int> g_rangeSaved;
static int Hook_in_range(void* self, void* a1, int a2) {
    if (self) {
        int* p = reinterpret_cast<int*>(reinterpret_cast<char*>(self) + 0x324);
        bool on = g_range.load();
        if (on) {
            int cur = *p;
            if (cur >= 1 && cur < 9999) {
                { std::lock_guard<std::mutex> lk(g_rangeMu); g_rangeSaved[self] = cur; }
                *p = 9999;
            }
        } else {
            std::lock_guard<std::mutex> lk(g_rangeMu);
            auto it = g_rangeSaved.find(self);
            if (it != g_rangeSaved.end() && *p >= 9999) { *p = it->second; g_rangeSaved.erase(it); }
        }
    }
    return g_origInRange ? g_origInRange(self, a1, a2) : 0;
}

// ---- 萝卜无敌：hook hurt（0x2e4b20） ----
static void Hook_hurt(void* self, void* target) {
    if (g_inv.load() && target && g_dmShared && g_helper21ff64 && g_creepClear && g_dmRmCreep) {
        void* dm = g_dmShared();
        if (dm && g_helper21ff64(target) == nullptr) {
            *reinterpret_cast<int*>(reinterpret_cast<char*>(dm) + 0x104) = 0;
            g_creepClear(target);
            if (*reinterpret_cast<void**>(reinterpret_cast<char*>(dm) + 0x140) == target) {
                *reinterpret_cast<void**>(reinterpret_cast<char*>(dm) + 0x140) = nullptr;
            }
            g_dmRmCreep(dm, target);
            return;
        }
    }
    if (g_origHurt) g_origHurt(self, target);
}

// ---- 无限金币：hook chk_money（0x227cd0）/ get_money（0x227d90）/ render（0x384a88） ----
static const int kGoldCap = 99999;
static const int kGemAdd = 50000;
static const int kPetAdd = 999;

static int Hook_chk_money(void* obj) {
    if (g_gold.load() && obj) {
        int money = *reinterpret_cast<int*>(reinterpret_cast<char*>(obj) + 0xb0);
        void* ptr = *reinterpret_cast<void**>(reinterpret_cast<char*>(obj) + 0x38);
        if (ptr) *reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(ptr) + 0xe7) = 0;
        int nw = money < kGoldCap ? money : kGoldCap;
        *reinterpret_cast<int*>(reinterpret_cast<char*>(obj) + 0xb0) = nw;
        *reinterpret_cast<int*>(reinterpret_cast<char*>(obj) + 0x180) = nw - 1;
    }
    return g_origChkMoney ? g_origChkMoney(obj) : 0;
}

static int Hook_get_money(void* obj) {
    if (g_gold.load() && obj) {
        int money = *reinterpret_cast<int*>(reinterpret_cast<char*>(obj) + 0xb0);
        void* ptr = *reinterpret_cast<void**>(reinterpret_cast<char*>(obj) + 0x38);
        if (ptr) *reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(ptr) + 0xe7) = 0;
        if (money < kGoldCap) {
            *reinterpret_cast<int*>(reinterpret_cast<char*>(obj) + 0xb0) = kGoldCap;
            *reinterpret_cast<int*>(reinterpret_cast<char*>(obj) + 0x180) = kGoldCap - 1;
        } else {
            *reinterpret_cast<int*>(reinterpret_cast<char*>(obj) + 0x180) = money - 1;
        }
    }
    return g_origGetMoney ? g_origGetMoney(obj) : 0;
}

static void Hook_render(void) {
    if (g_gold.load() && g_dmShared) {
        void* dm = g_dmShared();
        if (dm) {
            bool changed = false;
            void* ptr = *reinterpret_cast<void**>(reinterpret_cast<char*>(dm) + 0x38);
            if (ptr) *reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(ptr) + 0xe7) = 0;
            // 宝石补到 50000（自限：仅在低于上限时补差额）
            if (ptr && g_getMystone && g_addMystone) {
                int cur = g_getMystone(ptr);
                if (cur < kGemAdd) { g_addMystone(ptr, kGemAdd - cur); changed = true; }
            }
            // 宠物：每次开启只执行一次（与 WB render 的 999/999/0/999/999/0 参数一致）
            if (!g_goldPetDone.load() && g_petAdd) {
                void* p = *reinterpret_cast<void**>(reinterpret_cast<char*>(dm) + 0x20);
                if (p) { g_petAdd(p, kPetAdd, kPetAdd, 0, kPetAdd, kPetAdd, 0); g_goldPetDone.store(true); changed = true; }
            }
            int money = *reinterpret_cast<int*>(reinterpret_cast<char*>(dm) + 0xb0);
            if (money >= 0 && money < kGoldCap) {
                *reinterpret_cast<int*>(reinterpret_cast<char*>(dm) + 0xb0) = kGoldCap;
                *reinterpret_cast<int*>(reinterpret_cast<char*>(dm) + 0x180) = kGoldCap - 1;
                changed = true;
            }
            if (changed && g_saveAll) g_saveAll(dm);
        }
    }
    if (g_origRender) g_origRender();
}

// ---- 辅助 hook chk_dex（0x2e7340）：恒返回 0（与 WBQuartz 一致，内部校验绕过，不是菜单项） ----
static int Hook_chk_dex(void* a, void* b, void* c) {
    (void)a; (void)b; (void)c;
    return 0;
}

static void ResolveHelpers() {
    if (!g_dmShared) g_dmShared = reinterpret_cast<fn_ret_p>(FileOffToVa(kTargetLib, 0x225478));
    if (!g_helper21ff64) g_helper21ff64 = reinterpret_cast<fn_p_p>(FileOffToVa(kTargetLib, 0x21ff64));
    if (!g_creepClear) g_creepClear = reinterpret_cast<fn_v_p>(FileOffToVa(kTargetLib, 0x2215ec));
    if (!g_dmRmCreep) g_dmRmCreep = reinterpret_cast<fn_v_pp>(FileOffToVa(kTargetLib, 0x221bec));
    if (!g_getMystone) g_getMystone = reinterpret_cast<fn_i_p>(FileOffToVa(kTargetLib, 0x2ea2e4));
    if (!g_addMystone) g_addMystone = reinterpret_cast<fn_v_pi>(FileOffToVa(kTargetLib, 0x2eafc8));
    if (!g_petAdd) g_petAdd = reinterpret_cast<fn_v_piiiiii>(FileOffToVa(kTargetLib, 0x2a5720));
    if (!g_saveAll) g_saveAll = reinterpret_cast<fn_v_p>(FileOffToVa(kTargetLib, 0x225a90));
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
    add("subhp", 0x23aebc, 0xFC1B0FE8u, (void*)Hook_subhp, (void**)&g_origSubhp);
    add("hurt", 0x2e4b20, 0xD10283FFu, (void*)Hook_hurt, (void**)&g_origHurt);
    add("chk_money", 0x227cd0, 0xA9BE4FF4u, (void*)Hook_chk_money, (void**)&g_origChkMoney);
    add("get_money", 0x227d90, 0xF81E0FF3u, (void*)Hook_get_money, (void**)&g_origGetMoney);
    add("render", 0x384a88, 0xA9BF7BFDu, (void*)Hook_render, (void**)&g_origRender);
    add("in_range", 0x2dda20, 0xD103C3FFu, (void*)Hook_in_range, (void**)&g_origInRange);
    add("chk_dex", 0x2e7340, 0xD105C3FFu, (void*)Hook_chk_dex, (void**)&g_origChkDex);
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
Java_com_starry_magic_bwlb_BwlbHooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint gold, jint range) {
    (void)env; (void)cls;
    int d = (int)dmg; if (d < 1) d = 1; if (d > 100) d = 100;
    g_dmg.store(d);
    bool goldNow = gold != 0;
    bool goldBefore = g_gold.exchange(goldNow);
    if (!goldNow) g_goldPetDone.store(false);
    else if (!goldBefore) g_goldPetDone.store(false);
    g_inv.store(inv != 0);
    g_range.store(range != 0);
    LOGI(TPL_LOG " state dmg=%d inv=%d gold=%d range=%d", d, inv != 0 ? 1 : 0, goldNow ? 1 : 0, range != 0 ? 1 : 0);
    if (g_libReady.load() && AnyFeatureOn() && !g_hooksInstalled.load()) InstallAllHooks();
}