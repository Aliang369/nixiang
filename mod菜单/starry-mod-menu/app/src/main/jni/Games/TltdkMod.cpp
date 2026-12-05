// 贪婪洞窟 6.1.1 TapTap — Cocos2d-x 原生玩法 Hook。
//
// 静态闭环（libcocos2dcpp.so sha256 b076701c...）：
//   MonsterBase::doHurt(int,int,ATTACK_TYPE,bool) RVA 0x13cf7cc
//   Hero::addHp(float,bool,bool)                   RVA 0x138b77c
//   Hero::addCoin(int,ADD_COIN_TYPE)                RVA 0x138ba84
//
// 默认 0 hook；任一功能离开原版值后才懒装对应槽位。全部 orig 无条件转发。

#include "TltdkMod.h"

#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <mutex>
#include <setjmp.h>
#include <signal.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/SecStrings.hpp"
#include "Includes/Utils.hpp"

#define TL_LOG "[Tltdk]"

enum SlotIndex : int {
    kSlotDoHurt = 0,
    kSlotAddHp = 1,
    kSlotAddCoin = 2,
    kSlotCount = 3,
};

typedef void (*DoHurtFn)(void*, int, int, int, bool);
typedef void (*AddHpFn)(void*, float, bool, bool);
typedef void (*AddCoinFn)(void*, int, int);

static std::atomic<bool> g_libReady{false};
static std::atomic<int> g_dmgMul{1};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_goldX100{false};

static DoHurtFn g_origDoHurt = nullptr;
static AddHpFn g_origAddHp = nullptr;
static AddCoinFn g_origAddCoin = nullptr;

static thread_local bool t_inDoHurt = false;
static thread_local bool t_inAddHp = false;
static thread_local bool t_inAddCoin = false;

static std::atomic<bool> g_loggedDoHurt{false};
static std::atomic<bool> g_loggedAddHp{false};
static std::atomic<bool> g_loggedAddCoin{false};

static void LogFirstHit(std::atomic<bool>& logged, const char* name) {
    if (!logged.load(std::memory_order_relaxed) &&
        !logged.exchange(true, std::memory_order_relaxed)) {
        LOGI(TL_LOG " hit %s", name);
    }
}

struct ReentryGuard {
    bool& flag;
    explicit ReentryGuard(bool& f) : flag(f) { flag = true; }
    ~ReentryGuard() { flag = false; }
    ReentryGuard(const ReentryGuard&) = delete;
    ReentryGuard& operator=(const ReentryGuard&) = delete;
};

static int ClampDamageMultiplier(int value) {
    if (value < 1) return 1;
    if (value > 1000) return 1000;
    return value;
}

static int ScalePositive(int value, int multiplier) {
    if (value <= 0 || multiplier <= 1) return value;
    const int64_t scaled = static_cast<int64_t>(value) * multiplier;
    return scaled > INT_MAX ? INT_MAX : static_cast<int>(scaled);
}

static int ScaleCoinX100(int value) {
    if (value <= 0) return value;
    const int64_t scaled = static_cast<int64_t>(value) * 100;
    return scaled > INT_MAX ? INT_MAX : static_cast<int>(scaled);
}

// ============================================================================
// 安装期致命信号兜底：只保护 DobbyHook 调用和序言读取，不吞游戏正常崩溃。
// ============================================================================

static std::mutex g_installMutex;
static std::mutex g_guardMutex;

static thread_local sigjmp_buf t_faultJmp;
static thread_local volatile sig_atomic_t t_inGuard = 0;
static thread_local volatile sig_atomic_t t_faultDepth = 0;
static thread_local volatile int t_faultSig = 0;
static thread_local volatile void* t_faultAddr = nullptr;
static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;

static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::atomic<bool> g_guardArmed{false};
static bool g_lastFatal = false;  // g_installMutex 保护

static void TltdkFaultHandler(int sig, siginfo_t* si, void*) {
    if (t_inGuard) {
        if (++t_faultDepth > 4) {
            signal(sig, SIG_DFL);
            raise(sig);
            return;
        }
        t_faultSig = sig;
        t_faultAddr = si ? si->si_addr : nullptr;
        siglongjmp(t_faultJmp, 1);
    }

    const struct sigaction* old = sig == SIGSEGV ? &g_oldSegv
                               : sig == SIGBUS  ? &g_oldBus
                                                : &g_oldIll;
    if (old->sa_flags & SA_SIGINFO) {
        if (old->sa_sigaction && old->sa_sigaction != TltdkFaultHandler) {
            old->sa_sigaction(sig, si, nullptr);
            return;
        }
    } else if (old->sa_handler &&
               old->sa_handler != SIG_DFL &&
               old->sa_handler != SIG_IGN) {
        old->sa_handler(sig);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void ArmFaultGuardForThread() {
    if (t_altStackSet) return;
    t_altStackSet = true;
    stack_t ss{};
    ss.ss_sp = t_altStack;
    ss.ss_size = sizeof(t_altStack);
    if (sigaltstack(&ss, nullptr) != 0) {
        LOGW(TL_LOG " sigaltstack failed; install guard has no alternate stack");
    }
}

static void InstallFaultGuard() {
    if (g_guardArmed.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(g_guardMutex);
    if (g_guardArmed.load(std::memory_order_relaxed)) return;

    struct sigaction sa{};
    sa.sa_sigaction = TltdkFaultHandler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &g_oldSegv);
    sigaction(SIGBUS, &sa, &g_oldBus);
    sigaction(SIGILL, &sa, &g_oldIll);
    g_guardArmed.store(true, std::memory_order_release);
    LOGI(TL_LOG " install fault guard armed");
}

static bool ReadU32Guarded(const char* tag, const void* p, uint32_t* out) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        *out = *reinterpret_cast<const volatile uint32_t*>(p);
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    LOGW(TL_LOG " %s prologue read SIG(%d) @%p; skip slot",
         tag, static_cast<int>(t_faultSig), const_cast<void*>(t_faultAddr));
    return false;
}

static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        const int rc = DobbyHook(target, hook, orig);
        t_inGuard = 0;
        if (rc != 0) {
            LOGW(TL_LOG " %s DobbyHook failed rc=%d errno=%d", tag, rc, errno);
            return false;
        }
        return true;
    }
    t_inGuard = 0;
    g_lastFatal = true;
    if (orig) *orig = nullptr;
    LOGW(TL_LOG " %s DobbyHook SIG(%d) @%p; circuit-break slot",
         tag, static_cast<int>(t_faultSig), const_cast<void*>(t_faultAddr));
    return false;
}

// ============================================================================
// ELF/RVA 定位。该库首个 PT_LOAD 为 offset=0、vaddr=0，故文件偏移=RVA。
// 优先按导出 C++ 符号取真实入口；失败时用 maps/phdr 两条 RVA 路径交叉校验。
// ============================================================================

struct MapHit {
    void* address = nullptr;
    bool nonExecFallback = false;
};

static MapHit FileOffToVa(const char* lib, uintptr_t fileOff) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return {};

    char line[1024];
    void* bestExec = nullptr;
    void* bestData = nullptr;
    uintptr_t bestExecSpan = 0;
    uintptr_t bestDataSpan = 0;

    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, lib) || !std::strstr(line, ".so")) continue;

        uintptr_t start = 0;
        uintptr_t end = 0;
        uintptr_t off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &off) != 4) continue;
        if (end <= start) continue;

        const uintptr_t span = end - start;
        if (fileOff < off || fileOff - off >= span) continue;

        void* candidate = reinterpret_cast<void*>(start + (fileOff - off));
        if (std::strchr(perm, 'x')) {
            if (span > bestExecSpan) {
                bestExecSpan = span;
                bestExec = candidate;
            }
        } else if (span > bestDataSpan) {
            bestDataSpan = span;
            bestData = candidate;
        }
    }
    std::fclose(fp);

    if (bestExec) return {bestExec, false};
    if (bestData) return {bestData, true};
    return {};
}

struct PhdrHitContext {
    const char* lib;
    uintptr_t rva;
    void* address;
    uintptr_t base;
};

static int FindPhdrAddress(dl_phdr_info* info, size_t, void* opaque) {
    auto* ctx = static_cast<PhdrHitContext*>(opaque);
    if (!info || !info->dlpi_name || !std::strstr(info->dlpi_name, ctx->lib)) return 0;
    ctx->base = static_cast<uintptr_t>(info->dlpi_addr);
    ctx->address = reinterpret_cast<void*>(ctx->base + ctx->rva);
    return 1;
}

struct SlotDesc {
    const char* tag;
    uintptr_t rva;
    uint32_t expectInsn;
    const char* symbol;
};

static const SlotDesc kSlots[kSlotCount] = {
    {"doHurt", 0x13cf7cc, 0xD10243FFu,
     "_ZN11MonsterBase6doHurtEii11ATTACK_TYPEb"},
    {"addHp", 0x138b77c, 0xD10203FFu,
     "_ZN4Hero5addHpEfbb"},
    {"addCoin", 0x138ba84, 0xFC1C0FEAu,
     "_ZN4Hero7addCoinEi13ADD_COIN_TYPE"},
};

struct ResolvedEntry {
    void* address = nullptr;
    uintptr_t base = 0;
    const char* source = "";
    bool nonExecFallback = false;
};

static bool MatchesPrologue(const SlotDesc& slot, void* address) {
    if (!address) return false;
    uint32_t got = 0;
    if (!ReadU32Guarded(slot.tag, address, &got)) return false;
    if (got == slot.expectInsn) return true;
    LOGW(TL_LOG " %s candidate rejected got=0x%08X want=0x%08X",
         slot.tag, got, slot.expectInsn);
    return false;
}

static ResolvedEntry ResolveEntry(const SlotDesc& slot) {
    const char* lib = sec_lib_cocos2dcpp();
    InstallFaultGuard();

    void* handle = dlopen(lib, RTLD_NOW);
    if (handle) {
        dlerror();
        void* symbol = dlsym(handle, slot.symbol);
        if (symbol && MatchesPrologue(slot, symbol)) {
            ResolvedEntry hit{};
            hit.address = symbol;
            hit.base = reinterpret_cast<uintptr_t>(symbol) - slot.rva;
            hit.source = "dlsym";
            dlclose(handle);
            return hit;
        }
        if (symbol) {
            LOGW(TL_LOG " %s dlsym symbol prologue mismatch; trying RVA", slot.tag);
        } else {
            LOGW(TL_LOG " %s dlsym miss %s", slot.tag, slot.symbol);
        }
        dlclose(handle);
    } else {
        LOGW(TL_LOG " %s dlopen target failed: %s", slot.tag, dlerror());
    }

    const MapHit map = FileOffToVa(lib, slot.rva);
    if (map.address && MatchesPrologue(slot, map.address)) {
        ResolvedEntry hit{};
        hit.address = map.address;
        hit.base = reinterpret_cast<uintptr_t>(map.address) - slot.rva;
        hit.source = map.nonExecFallback ? "maps-nonexec" : "maps-exec";
        hit.nonExecFallback = map.nonExecFallback;
        return hit;
    }

    PhdrHitContext ctx{lib, slot.rva, nullptr, 0};
    dl_iterate_phdr(FindPhdrAddress, &ctx);
    if (ctx.address && MatchesPrologue(slot, ctx.address)) {
        ResolvedEntry hit{};
        hit.address = ctx.address;
        hit.base = ctx.base;
        hit.source = "phdr";
        return hit;
    }

    LOGW(TL_LOG " %s all static locators failed (rva=0x%lX)",
         slot.tag, static_cast<unsigned long>(slot.rva));
    return {};
}

static bool HookSlotAtEntry(const SlotDesc& slot, const ResolvedEntry& hit,
                            void* hook, void** orig) {
    if (!hit.address || !MatchesPrologue(slot, hit.address)) return false;
    if (!DobbyHookGuarded(slot.tag, hit.address, hook, orig)) return false;
    if (!orig || !*orig) {
        LOGW(TL_LOG " %s DobbyHook returned null orig", slot.tag);
        g_lastFatal = true;  // 防止下一轮对已改写入口重复装钩
        return false;
    }

    LOGI(TL_LOG " hook %s base=0x%lX entry=%p rd=1 rva=0x%lX src=%s%s",
         slot.tag,
         static_cast<unsigned long>(hit.base),
         hit.address,
         static_cast<unsigned long>(slot.rva),
         hit.source,
         hit.nonExecFallback ? " fallback=1" : "");
    LOGI(TL_LOG " DobbyHook %s rc=0 errno=0 orig=%p", slot.tag, *orig);
    LOGI(TL_LOG " armed %s", slot.tag);
    return true;
}

// ============================================================================
// 三个玩法入口。
// ============================================================================

static void Hooked_DoHurt(void* self, int w1, int w2, int type, bool show) {
    DoHurtFn orig = g_origDoHurt;
    if (!orig) return;
    if (t_inDoHurt) {
        orig(self, w1, w2, type, show);
        return;
    }
    ReentryGuard guard(t_inDoHurt);

    const int multiplier = g_dmgMul.load(std::memory_order_relaxed);
    const int outW1 = ScalePositive(w1, multiplier);
    const int outW2 = ScalePositive(w2, multiplier);
    LogFirstHit(g_loggedDoHurt, "doHurt");
    orig(self, outW1, outW2, type, show);
}

static void Hooked_AddHp(void* self, float hpDelta, bool flag1, bool flag2) {
    AddHpFn orig = g_origAddHp;
    if (!orig) return;
    if (t_inAddHp) {
        orig(self, hpDelta, flag1, flag2);
        return;
    }
    ReentryGuard guard(t_inAddHp);

    if (g_inv.load(std::memory_order_relaxed) && hpDelta < 0.0f) {
        hpDelta = 0.0f;
    }
    LogFirstHit(g_loggedAddHp, "addHp");
    orig(self, hpDelta, flag1, flag2);
}

static void Hooked_AddCoin(void* self, int coinDelta, int type) {
    AddCoinFn orig = g_origAddCoin;
    if (!orig) return;
    if (t_inAddCoin) {
        orig(self, coinDelta, type);
        return;
    }
    ReentryGuard guard(t_inAddCoin);

    if (g_goldX100.load(std::memory_order_relaxed)) {
        coinDelta = ScaleCoinX100(coinDelta);
    }
    LogFirstHit(g_loggedAddCoin, "addCoin");
    orig(self, coinDelta, type);
}

// ============================================================================
// 逐槽懒装、有限重试、信号熔断。
// ============================================================================

static bool g_slotInstalled[kSlotCount] = {};
static bool g_slotDead[kSlotCount] = {};
static int g_slotAttempts[kSlotCount] = {};
static const int kMaxInstallAttempts = 5;
static std::atomic<int> g_installedCount{0};

static bool NeedSlot(int index) {
    switch (index) {
        case kSlotDoHurt:
            return g_dmgMul.load(std::memory_order_relaxed) > 1;
        case kSlotAddHp:
            return g_inv.load(std::memory_order_relaxed);
        case kSlotAddCoin:
            return g_goldX100.load(std::memory_order_relaxed);
        default:
            return false;
    }
}

static bool InstallSlot(int index) {
    const SlotDesc& slot = kSlots[index];
    const ResolvedEntry hit = ResolveEntry(slot);
    switch (index) {
        case kSlotDoHurt:
            return HookSlotAtEntry(slot, hit, reinterpret_cast<void*>(Hooked_DoHurt),
                                   reinterpret_cast<void**>(&g_origDoHurt));
        case kSlotAddHp:
            return HookSlotAtEntry(slot, hit, reinterpret_cast<void*>(Hooked_AddHp),
                                   reinterpret_cast<void**>(&g_origAddHp));
        case kSlotAddCoin:
            return HookSlotAtEntry(slot, hit, reinterpret_cast<void*>(Hooked_AddCoin),
                                   reinterpret_cast<void**>(&g_origAddCoin));
        default:
            return false;
    }
}

static void SyncHooks() {
    if (!g_libReady.load(std::memory_order_acquire)) return;

    bool hasPending = false;
    for (int i = 0; i < kSlotCount; ++i) {
        if (NeedSlot(i) && !g_slotInstalled[i] && !g_slotDead[i]) {
            hasPending = true;
            break;
        }
    }
    if (!hasPending) return;

    std::lock_guard<std::mutex> lock(g_installMutex);
    int attempted = 0;
    int installedNow = 0;
    int dead = 0;
    for (int i = 0; i < kSlotCount; ++i) {
        if (!NeedSlot(i) || g_slotInstalled[i]) continue;
        if (g_slotDead[i]) {
            ++dead;
            continue;
        }

        ++attempted;
        ++g_slotAttempts[i];
        g_lastFatal = false;
        if (InstallSlot(i)) {
            g_slotInstalled[i] = true;
            ++installedNow;
            g_installedCount.fetch_add(1, std::memory_order_relaxed);
        } else if (g_lastFatal || g_slotAttempts[i] >= kMaxInstallAttempts) {
            g_slotDead[i] = true;
            ++dead;
            LOGW(TL_LOG " slot[%d] %s circuit-break after %d attempt(s)",
                 i, kSlots[i].tag, g_slotAttempts[i]);
        }
    }

    if (attempted > 0) {
        LOGI(TL_LOG " install pass attempted=%d ok=%d dead=%d installed=%d/%d",
             attempted, installedNow, dead,
             g_installedCount.load(std::memory_order_relaxed), kSlotCount);
    }
}

// ============================================================================
// modern 注册表回调。
// ============================================================================

bool Tltdk_TryInit(JavaVM*) {
    if (g_libReady.load(std::memory_order_acquire)) {
        SyncHooks();
        return true;
    }
    if (!isLibraryLoaded(sec_lib_cocos2dcpp())) return false;

    g_libReady.store(true, std::memory_order_release);
    LOGI(TL_LOG " lib ready (dlsym-first, lazy hooks)");
    SyncHooks();
    return true;
}

bool Tltdk_IsReady() {
    return g_libReady.load(std::memory_order_acquire);
}

void Tltdk_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case TLTDK_FEAT_DMG_MUL:
            if (!enabled) g_dmgMul.store(1, std::memory_order_relaxed);
            break;
        case TLTDK_FEAT_INV:
            g_inv.store(enabled, std::memory_order_relaxed);
            break;
        case TLTDK_FEAT_GOLD_X100:
            g_goldX100.store(enabled, std::memory_order_relaxed);
            break;
        default:
            return;
    }
    LOGI(TL_LOG " feature #%d = %d", featNum, enabled ? 1 : 0);
    SyncHooks();
}

void Tltdk_OnValueChanged(int featNum, int value) {
    if (featNum != TLTDK_FEAT_DMG_MUL) return;
    const int clamped = ClampDamageMultiplier(value);
    g_dmgMul.store(clamped, std::memory_order_relaxed);
    LOGI(TL_LOG " damage multiplier = %d", clamped);
    SyncHooks();
}

void Tltdk_Tick(const bool* features, const int* values) {
    if (features) {
        g_inv.store(features[TLTDK_FEAT_INV], std::memory_order_relaxed);
        g_goldX100.store(features[TLTDK_FEAT_GOLD_X100], std::memory_order_relaxed);
    }
    if (values) {
        g_dmgMul.store(ClampDamageMultiplier(values[TLTDK_FEAT_DMG_MUL]),
                       std::memory_order_relaxed);
    }

    if (!g_libReady.load(std::memory_order_acquire) &&
        isLibraryLoaded(sec_lib_cocos2dcpp())) {
        g_libReady.store(true, std::memory_order_release);
        LOGI(TL_LOG " lib ready (Tick fallback)");
    }
    SyncHooks();
}

void Tltdk_ForceClear() {
    g_dmgMul.store(1, std::memory_order_relaxed);
    g_inv.store(false, std::memory_order_relaxed);
    g_goldX100.store(false, std::memory_order_relaxed);
    t_inDoHurt = false;
    t_inAddHp = false;
    t_inAddCoin = false;
    LOGI(TL_LOG " force clear: all features back to vanilla");
}
