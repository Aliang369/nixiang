// ============================================================================
//  星光菜单游戏模块 — 标准骨架 v3.1（注册表版，复制后按 TODO 填空）
//
//  生成：bash mod菜单/starry-mod-menu/scripts/new_game_mod.sh {Game}
//        → 四件套 {Game}Mod.h/.cpp + {Game}Entry.cpp + Android_{tag}.mk
//        入口走 MainModern.cpp 注册表（不改 Main.cpp / GameConfig.h / 公共 Android.mk）
//
//  ★ 内置防闪退设施是「代码」不是「文档约定」，删任何一节都可能复现历史闪退：
//      默认 0 hook（懒装） / 双路径挂点 / RVA 漂移拒绝 / 幂等安装 /
//      orig 必调 / reenter 防递归 / SafeWrite 校验写 / 类名缓存 / Tick 轻量
//    v3.1（2026-10-02，疾风骑士 60.0.1 实战下沉）另加三件，见 §④：
//      并发装钩互斥 / 致命信号兜底（sigsetjmp 保护区 + sigaltstack） / 槽位熔断
//
//  铁律全文：docs/GAME_MOD_GUIDE.md + skill/re-implement/hook-rules.md
//
//  功能实现分层（定稿 2026-09-09，详见 GAME_MOD_GUIDE.md）：
//    数据型（无敌=HP回写 / 属性增益 / 资源锁定）
//        → 偏移定位 + SafeWrite 直写，Tick 轮询维持（零 hook 痕迹，防封首选；
//          开关全关 = 零改写）
//    行为型（改判定 / 伤害结算 / 拦截上报）
//        → Dobby hook：RVA 优先（序言校验），RVA 失效自动转按名（本骨架 HookSlot 双路径）
//    字节 patch 改函数 → 默认禁用（E15–E18 死路清单）
// ============================================================================

#include "DudlMod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <mutex>      // §④ 装钩互斥
#include <setjmp.h>   // §④ sigsetjmp 保护区
#include <signal.h>   // §④ 致命信号兜底

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;

// 生成器把 [Dudl] 替换为本游戏标签（如 [jfqs]），日志过滤用 adb logcat -s Mod_Menu
#define TPL_LOG "[Dudl]"

// 注册表模式不依赖 GameConfig.h（legacy 配置中心）。
// Cocos 系生成后把下面这处（含各 hook 内引用）统一换成目标库名。
#define TPL_TARGET_LIB sec_lib_il2cpp()

// ============================================================================
//  ① 开关与 orig 指针
//     g_libReady = 「库已映射」≠「已挂钩」；全开关关闭时应当保持 0 个 hook。
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_anyRvaHit{false};   // 至少一个 RVA 命中 = 镜像已解密且基线未漂
static std::atomic<bool> g_inv{false};
static std::atomic<int>  g_dmg{1};   // 1–100，1 = 不放大
static std::atomic<int>  g_spd{1};   // 1–3，1 = 原速
static std::atomic<bool> g_reenter{false};

// TakeDamage 是 16 参 + sret(x8) 的方法，C 签名无法表达 x8 传参；
// replacement 走裸汇编 thunk，原函数由 asm 里的 br 调用 ⇒ 这里只需要一个指针槽。
typedef void (*TakeDamage_t)();
extern "C" TakeDamage_t g_origTakeDamage = nullptr;

typedef float (*GetDeltaTime_t)(void* method);
static GetDeltaTime_t g_origGetDeltaTime = nullptr;

// ============================================================================
//  ② 字段偏移与 RVA
//     TODO：全部来自 dump.cs / IDA / Trace 实测，禁止猜；换包必须重 dump。
// ============================================================================
enum : size_t {
    kOffUnitType = 0x3A0,   // Trickcal.Ingame.Unit::unitType（Sf3Inspect 实测）
};

enum : int {
    kUnitNone           = 0,
    kUnitHero           = 1,
    kUnitMonster        = 2,
    kUnitSummonedObject = 3,
};

enum : int {
    kDmgMin = 1,
    kDmgMax = 100,
    kSpdMin = 1,
    kSpdMax = 3,
};

// 1.7.0（vc17016）LibCpp2IL/IDA 实测，原版运行时内存逐字节核对过。
enum : uintptr_t {
    kRvaTakeDamage  = 0x7B10548u,
    kRvaGetDeltaTime = 0xEE7F124u,
    // libil2cpp 的 RX LOAD：file 0x5D6F8C0 / vaddr 0x5D738C0 ⇒ 差值恒 0x4000。
    // FileOffToVa 收的是 file_off，HookAtRva 必须先减掉这段。
    kElfSegDelta     = 0x4000u,
};
enum : uint32_t {
    // TakeDamage 40 B 壳签名首 4 B：ED 33 B7 6D（stp d13,d12,[sp,#-0x30]!）
    kInsnTakeDamage  = 0x6DB733EDu,
    // get_deltaTime 40 B 壳签名首 4 B：FE 4F BF A9（stp x30,x19,[sp,#-0x10]!）
    kInsnGetDeltaTime = 0xA9BF4FFEu,
};

// ============================================================================
//  ③ 安全助手（防闪退核心；新代码禁止绕开它们裸读写内存）
// ============================================================================
static bool OkPtr(void* p) { return p && Il2Cpp::IsValidHeapPtr(p); }

static void SafeWriteI32(void* obj, size_t off, int32_t v) {
    if (!OkPtr(obj)) return;
    Il2Cpp::WriteI32(obj, off, v);
}

static void SafeWriteF32(void* obj, size_t off, float v) {
    if (!OkPtr(obj)) return;
    Il2Cpp::WriteF32(obj, off, v);
}

static int32_t SafeReadI32(void* obj, size_t off, int32_t defv) {
    if (!OkPtr(obj)) return defv;
    return Il2Cpp::ReadI32(obj, off);
}

// 类名缓存：热路径禁止每帧 object_class + class_name 解析（类指针不变就不重取）
struct ClassNameCache {
    void* klass = nullptr;
    char  name[40] = {};
    bool  valid = false;
};

static const char* CacheClassName(ClassNameCache& cache, void* obj) {
    if (!OkPtr(obj)) return "";
    void* k = GetApi().object_class(obj);
    if (!k) return "";
    if (cache.valid && cache.klass == k) return cache.name;
    const char* n = GetApi().class_name(k);
    cache.klass = k;
    cache.valid = true;
    std::snprintf(cache.name, sizeof(cache.name), "%s", n ? n : "");
    return cache.name;
}

static bool NameHas(const char* got, const char* needle) {
    if (!got || !needle || !*needle) return false;
    return std::strstr(got, needle) != nullptr;
}

// ============================================================================
//  ④ 并发 + 致命信号兜底 + 槽位熔断（v3.1 新增，来自疾风骑士 60.0.1 实战）
//
//  为什么需要（三段真实事故，删任一段都会复现）：
//    (1) 并发装钩竞态：UI 线程与游戏线程同时进入 SyncHooks()，
//        HookSlotInstall 的「幂等」判断是 check-then-act 非原子
//        ⇒ 同一地址被 DobbyHook 两次 ⇒ DobbyCodePatch 越界 memcpy
//        ⇒ SIGSEGV(SEGV_ACCERR)，栈：
//           __memcpy_aarch64_simd ← DobbyCodePatch+96 ← DobbyHook+216
//        修法：g_installMutex 串行化 + double-check。
//    (2) DobbyHook 返回码接不住 Dobby 内部的进程级 SIGSEGV：
//        必须用 sigsetjmp 保护区把「装钩」和「读序言」包起来，
//        炸了就跳过该槽位、游戏继续跑。
//    (3) hook 体内会执行游戏/第三方代码（例如免广告直接 Invoke 游戏发奖回调，
//        回调里可能读到尚未填充的字段 ⇒ null-deref）：
//        用 RunGuarded 包住回调，炸了吞掉 + 记日志，不整包崩。
//
//  sigaltstack 是 per-thread 的，备用栈必须 thread_local；
//  故障态同理必须 thread_local（hook 体会在 UI 线程 / 游戏线程 / SDK 回调线程并发执行）。
// ============================================================================

// ---- 4.1 互斥：装钩串行 ----
static std::mutex g_installMutex;   // 保护「装钩全过程」，只在 SyncHooks 里取
static std::mutex g_guardMutex;     // 只保护一次性「安装信号处理器」动作

// ---- 4.2 本线程故障态（thread_local：hook 体在多线程并发） ----
static thread_local sigjmp_buf              t_faultJmp;
static thread_local volatile sig_atomic_t   t_inGuard    = 0;   // 是否正在保护区内
static thread_local volatile sig_atomic_t   t_faultDepth = 0;   // 保护区嵌套/连炸计数
static thread_local volatile int            t_faultSig   = 0;   // 最近一次致命信号号
static thread_local volatile void*          t_faultAddr  = nullptr; // 最近一次故障地址

// 备用信号栈（SIGSEGV 时原栈可能已不可用）；64KB/线程，per-thread 必须 thread_local
static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;

// ---- 4.3 被链式接管的旧处理器 ----
static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::atomic<bool> g_guardArmed{false};
// 装钩期是否发生过致命信号：只在 g_installMutex 保护下读写
static bool g_lastFatal = false;

// ---- 4.4 故障处理器 ----
static void TplFaultHandler(int sig, siginfo_t* si, void* /*uc*/) {
    if (t_inGuard) {
        // 保护区内连炸：说明保护区本身不可靠，交回系统默认行为（宁可崩，不要死循环）
        if (++t_faultDepth > 4) {
            signal(sig, SIG_DFL);
            raise(sig);
            return;
        }
        t_faultSig  = sig;
        t_faultAddr = si ? si->si_addr : nullptr;
        siglongjmp(t_faultJmp, 1);   // 永不返回
    }

    // 保护区外：链回旧处理器，再走默认
    const struct sigaction* old = (sig == SIGSEGV) ? &g_oldSegv
                               : (sig == SIGBUS)  ? &g_oldBus
                                                  : &g_oldIll;
    if (old->sa_sigaction && old->sa_sigaction != TplFaultHandler) {
        old->sa_sigaction(sig, si, nullptr);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

// ---- 4.5 为本线程挂上备用信号栈（懒执行，失败降级为无备用栈） ----
static void ArmFaultGuardForThread() {
    if (t_altStackSet) return;
    t_altStackSet = true;
    stack_t ss;
    std::memset(&ss, 0, sizeof(ss));
    ss.ss_sp    = t_altStack;
    ss.ss_size  = sizeof(t_altStack);
    ss.ss_flags = 0;
    if (sigaltstack(&ss, nullptr) != 0) {
        LOGW(TPL_LOG " sigaltstack failed — 兜底降级为无备用栈");
    }
}

// ---- 4.6 一次性安装进程级处理器 ----
static void InstallFaultGuard() {
    if (g_guardArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_guardMutex);
    if (g_guardArmed.load()) return;

    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = TplFaultHandler;
    sa.sa_flags     = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);

    sigaction(SIGSEGV, &sa, &g_oldSegv);
    sigaction(SIGBUS,  &sa, &g_oldBus);
    sigaction(SIGILL,  &sa, &g_oldIll);

    g_guardArmed.store(true);
    LOGI(TPL_LOG " fault guard armed (SIGSEGV/SIGBUS/SIGILL, altstack=%zu)",
         sizeof(t_altStack));
}

// ---- 4.7 保护区包装器 ----
// 装钩：Dobby 内部崩（返回码接不住的那种）⇒ 返回 false + 置 g_lastFatal
static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        int rc = DobbyHook(target, hook, orig);
        t_inGuard = 0;
        if (rc != 0) {
            LOGW(TPL_LOG " %s dobby fail rc=%d", tag, rc);
            return false;
        }
        return true;
    }
    // longjmp 回来：保护区内的致命信号已被吞掉
    t_inGuard = 0;
    g_lastFatal = true;
    LOGW(TPL_LOG " %s dobby SIG(%d) @%p — 槽位熔断，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    if (orig) *orig = nullptr;   // ★ 必须清掉可能被半写的 orig，否则后续调用跳到野指针
    return false;
}

// 读序言（RVA 漂移校验）：读坏页也会炸，同样走保护区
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
    LOGW(TPL_LOG " %s prologue read SIG(%d) @%p — 跳过该槽位",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

// 跑第三方代码（游戏回调 / SDK 回调）：炸了吞掉，只记日志
static bool RunGuarded(const char* tag, void (*fn)(void*), void* arg) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        fn(arg);
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    LOGW(TPL_LOG " %s 回调内 SIG(%d) @%p — 已吞掉，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

// ---- 4.8 槽位熔断 ----
// 装钩期炸过的槽位，本次会话不再重试（否则 Tick 每轮再炸一次 ⇒ 每轮一次闪退）
static const int kSlotsMax = 64;
static bool g_slotDead[kSlotsMax];                    // 只在 g_installMutex 下读写
static std::atomic<int> g_installedCount{0};

// ============================================================================
//  ⑤ 双路径挂点机器（提炼自 WhrhxMod 实测；禁 base+RVA、禁全 RX 盲扫）
// ============================================================================
static bool IsLibMapLine(const char* line, const char* lib) {
    return std::strstr(line, lib) != nullptr && std::strstr(line, ".so") != nullptr;
}

// file_off → 运行时 VA：libil2cpp 是分段映射，base+RVA 会挂到错误地址，
// 必须扫 /proc/self/maps 只取可执行段，并在覆盖该 file_off 的段里取最大 span。
static void* FileOffToVa(const char* lib, uintptr_t fileOff) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;

    char line[768];
    void* best = nullptr;
    uintptr_t bestSpan = 0;

    while (std::fgets(line, sizeof(line), fp)) {
        if (!IsLibMapLine(line, lib)) continue;

        uintptr_t start = 0, end = 0, off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &off) != 4) continue;
        if (!std::strchr(perm, 'x')) continue;   // 只要可执行段
        if (end <= start) continue;

        uintptr_t span = end - start;
        if (fileOff >= off && fileOff < off + span) {
            if (span > bestSpan) {
                bestSpan = span;
                best = reinterpret_cast<void*>(start + (fileOff - off));
            }
        }
    }
    std::fclose(fp);
    return best;
}

// 兜底：TSS 若把解密后的 RX 段映射成匿名段（maps 行不含 so 名），FileOffToVa 会 miss。
// 标准 ELF 的 load bias = 最低 off=0 映射的起始地址；base + RVA 仍是正确 VA。
// 只作为候选，调用方仍用序言校验把关，不盲信。
static void* RvaToVaByBase(const char* lib, uintptr_t rva) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;
    char line[768];
    uintptr_t base = UINTPTR_MAX;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!IsLibMapLine(line, lib)) continue;
        uintptr_t start = 0, end = 0, off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &off) != 4) continue;
        if (end <= start) continue;
        if (off == 0 && start < base) base = start;
    }
    std::fclose(fp);
    if (base == UINTPTR_MAX) return nullptr;
    return reinterpret_cast<void*>(base + rva);
}

static bool HookAtRva(const char* tag, uintptr_t rva, uint32_t expectInsn,
                      void* hook, void** orig) {
    void* cand[2] = {
        FileOffToVa(TPL_TARGET_LIB, rva - kElfSegDelta),
        RvaToVaByBase(TPL_TARGET_LIB, rva),
    };
    for (int i = 0; i < 2; ++i) {
        void* va = cand[i];
        if (!va) continue;
        if (i > 0 && va == cand[0]) continue;
        if (expectInsn) {
            uint32_t got = 0;
            if (!ReadU32Guarded(tag, va, &got)) continue;
            if (got == 0 || got == 0xFFFFFFFFu || got != expectInsn) {
                LOGW(TPL_LOG " %s cand%d @%p prologue=0x%08X want=0x%08X",
                     tag, i, va, got, expectInsn);
                continue;
            }
        }
        if (!DobbyHookGuarded(tag, va, hook, orig)) {
            LOGW(TPL_LOG " %s dobby fail @rva 0x%lX cand%d %p",
                 tag, (unsigned long)rva, i, va);
            continue;
        }
        g_anyRvaHit.store(true);
        LOGI(TPL_LOG " %s hooked @rva 0x%lX (cand%d %p)",
             tag, (unsigned long)rva, i, va);
        return true;
    }
    LOGW(TPL_LOG " %s rva 0x%lX no verified candidate — try by-name", tag, (unsigned long)rva);
    return false;
}

static bool EnsureApi() {
    if (GetApi().ready) return true;
    return GetApi().Load(TPL_TARGET_LIB);
}

static void* FindClassNs(const char* ns, const char* name) {
    size_t n = 0;
    void** asms = GetApi().Assemblies(&n);
    for (size_t i = 0; asms && i < n; ++i) {
        void* img = GetApi().ImageOf(asms[i]);
        if (!img) continue;
        void* k = GetApi().ClassFromName(img, ns, name);
        if (k) return k;
    }
    return nullptr;
}

// 类/方法缺失只记日志降级，绝不让整包失败（hook-rules §17）
static bool HookByName(const char* tag, const char* ns, const char* cls,
                       const char* method, int argc, void* hook, void** orig) {
    if (!EnsureApi()) {
        LOGW(TPL_LOG " %s api not ready — will retry via Tick", tag);
        return false;
    }

    void* k = FindClassNs(ns, cls);
    if (!k) k = GetApi().FindClassByShortName(cls);
    if (!k) {
        LOGW(TPL_LOG " %s class miss %s — degrade", tag, cls);
        return false;
    }

    void* mi = GetApi().GetMethod(k, method, argc);
    if (!mi) {
        LOGW(TPL_LOG " %s method miss %s.%s(argc=%d) — degrade, install others",
             tag, cls, method, argc);
        return false;
    }

    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) {
        LOGW(TPL_LOG " %s bad method ptr %s.%s", tag, cls, method);
        return false;
    }

    if (!DobbyHookGuarded(tag, fn, hook, orig)) return false;
    LOGI(TPL_LOG " %s hooked by-name %s.%s(argc=%d)", tag, cls, method, argc);
    return true;
}

struct HookSlot {
    const char* tag;
    uintptr_t   rva;          // 0 = 只走按名
    uint32_t    expectInsn;   // 0 = 不校验序言；实测后回填
    const char* ns;
    const char* cls;
    const char* method;
    int         argc;
    void*       hookFn;
    void**      origPtr;
};

// 幂等安装（防同址双 Dobby 叠钩 SIGSEGV）→ RVA 优先 → 失败转按名
static bool HookSlotInstall(const HookSlot& s) {
    if (s.origPtr && *s.origPtr) return true;
    if (s.rva && HookAtRva(s.tag, s.rva, s.expectInsn, s.hookFn, s.origPtr)) return true;
    // 本作原版 libil2cpp 由 TSS 在运行时解密：镜像未解密时按名解析会真调进 il2cpp
    // （FW-19/FW-20 毒线程崩溃）。只有至少一个 RVA 命中（= 已解密且基线未漂）才允许按名兜底。
    if (!g_anyRvaHit.load()) return false;
    return HookByName(s.tag, s.ns, s.cls, s.method, s.argc, s.hookFn, s.origPtr);
}

// ============================================================================
//  ⑥ hook 函数与挂点表
//     铁律：一个具体方法一个槽；绝不 hook 共享 invoke 入口。
// ============================================================================
// TakeDamage remap（斌哥 libwbmod.so 逻辑的静态复刻）：
//   a = defender.unitType, b = attacker.unitType
//   a==Monster && g_dmg>=2          -> damage * g_dmg
//   a==Hero    && g_inv && b!=Hero  -> 0
extern "C" int64_t DudlRemapDamage(void* self, void* attacker, int64_t damage) {
    const bool inv  = g_inv.load(std::memory_order_relaxed);
    const int  mult = g_dmg.load(std::memory_order_relaxed);
    if (!inv && mult < 2) return damage;

    int a = -1;
    int b = -1;
    if (self && Il2Cpp::IsReadableRange((uintptr_t)self + kOffUnitType, 4)) {
        a = Il2Cpp::ReadI32(self, kOffUnitType);
    }
    if (attacker && Il2Cpp::IsReadableRange((uintptr_t)attacker + kOffUnitType, 4)) {
        b = Il2Cpp::ReadI32(attacker, kOffUnitType);
    }

    if (a == kUnitMonster && mult >= 2) {
        return damage * static_cast<int64_t>(mult);
    }
    if (a == kUnitHero && inv && b != kUnitHero) {
        return 0;
    }
    return damage;
}

// 16 参 + sret(x8) 方法：x0–x8 / d0–d3 全保存，只把 x3(_damage) 换成 remap 结果，
// 其余原样交给原函数。后续参数在调用者栈上，本帧只分配在 sp 之下，恢复 sp 后原样可见。
extern "C" __attribute__((naked)) void Hooked_TakeDamage() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-0x90]!\n"
        "mov x29, sp\n"
        "stp x0, x1, [sp, #0x10]\n"
        "stp x2, x3, [sp, #0x20]\n"
        "stp x4, x5, [sp, #0x30]\n"
        "stp x6, x7, [sp, #0x40]\n"
        "str x8, [sp, #0x50]\n"
        "stp d0, d1, [sp, #0x60]\n"
        "stp d2, d3, [sp, #0x70]\n"
        "ldr x0, [sp, #0x10]\n"   // this
        "ldr x1, [sp, #0x20]\n"   // attacker
        "ldr x2, [sp, #0x28]\n"   // damage
        "bl DudlRemapDamage\n"
        "str x0, [sp, #0x28]\n"
        "ldp d2, d3, [sp, #0x70]\n"
        "ldp d0, d1, [sp, #0x60]\n"
        "ldr x8, [sp, #0x50]\n"
        "ldp x6, x7, [sp, #0x40]\n"
        "ldp x4, x5, [sp, #0x30]\n"
        "ldp x2, x3, [sp, #0x20]\n"
        "ldp x0, x1, [sp, #0x10]\n"
        "ldp x29, x30, [sp], #0x90\n"
        "adrp x9, g_origTakeDamage\n"
        "add x9, x9, :lo12:g_origTakeDamage\n"
        "ldr x9, [x9]\n"
        "cbz x9, 1f\n"
        "br x9\n"
        "1:\n"
        "ret\n"
    );
}

// UnityEngine.Time::get_deltaTime() —— 静态方法，末参 MethodInfo*
static float Hooked_GetDeltaTime(void* method) {
    if (!g_origGetDeltaTime) return 0.0166667f;
    const float dt = g_origGetDeltaTime(method);
    const int spd = g_spd.load(std::memory_order_relaxed);
    if (spd >= 2 && dt > 0.0f) return dt * static_cast<float>(spd);
    return dt;
}

static const HookSlot kSlots[] = {
    {"TakeDamage", kRvaTakeDamage, kInsnTakeDamage,
     "Trickcal.Ingame", "Unit", "TakeDamage", 16,
     (void*)Hooked_TakeDamage, (void**)&g_origTakeDamage},
    {"get_deltaTime", kRvaGetDeltaTime, kInsnGetDeltaTime,
     "UnityEngine", "Time", "get_deltaTime", 0,
     (void*)Hooked_GetDeltaTime, (void**)&g_origGetDeltaTime},
};

// ============================================================================
//  ⑦ 分组安装 + 懒装（全开关关 = 0 hook）
// ============================================================================
static const int kSlotsCount = (int)(sizeof(kSlots) / sizeof(kSlots[0]));

static int InstallBattleHooks() {
    int ok = 0, dead = 0;
    for (int i = 0; i < kSlotsCount && i < kSlotsMax; ++i) {
        if (g_slotDead[i]) { ++dead; continue; }        // 熔断，跳过
        g_lastFatal = false;
        if (HookSlotInstall(kSlots[i])) {
            ++ok;
        } else if (g_lastFatal) {
            g_slotDead[i] = true;                       // 永久拉黑（本次会话）
            LOGW(TPL_LOG " slot[%d] %s 已熔断（装钩期致命信号），本次会话不再重试",
                 i, kSlots[i].tag);
        }
    }
    LOGI(TPL_LOG " install pass: ok=%d dead=%d/%d", ok, dead, kSlotsCount);
    if (ok > 0) g_anyHooked.store(true);
    return ok;
}

static bool AnyFeatureOn() {
    return g_inv.load() || g_dmg.load() >= 2 || g_spd.load() >= 2;
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!AnyFeatureOn()) return;                        // 全关：不装、也不卸载
    if (g_installedCount.load() >= kSlotsCount) return; // 快路径：已装齐

    std::lock_guard<std::mutex> lk(g_installMutex);     // ★ 串行化，防并发双挂
    if (g_installedCount.load() >= kSlotsCount) return; // double-check
    g_installedCount.store(InstallBattleHooks());
}

// ============================================================================
//  ⑧ 对外接口（ModEntry.h 注册表契约，签名不可改）
// ============================================================================
bool Dudl_TryInit(JavaVM* /*vm*/) {
    if (g_libReady.load()) return true;
    if (!isLibraryLoaded(TPL_TARGET_LIB)) return false;

    InstallFaultGuard();          // §④ 先装兜底，再装钩
    g_libReady.store(true);
    SyncHooks();                  // 已 ON 的开关立即装；全关保持 0 hook
    LOGI(TPL_LOG " lib ready (dual-path, lazy hooks)");
    return true;
}

bool Dudl_IsReady() {
    return g_libReady.load();
}

void Dudl_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case DUDL_FEAT_INV: g_inv.store(enabled); break;
        default: break;
    }
    SyncHooks();
}

void Dudl_OnValueChanged(int featNum, int value) {
    if (featNum == DUDL_FEAT_DMG) {
        int v = value;
        if (v < kDmgMin) v = kDmgMin;
        if (v > kDmgMax) v = kDmgMax;
        g_dmg.store(v);
        LOGI(TPL_LOG " damage multiplier=%d", v);
    } else if (featNum == DUDL_FEAT_SPD) {
        int v = value;
        if (v < kSpdMin) v = kSpdMin;
        if (v > kSpdMax) v = kSpdMax;
        g_spd.store(v);
        LOGI(TPL_LOG " battle speed=%d", v);
    }
    SyncHooks();
}

void Dudl_Tick(const bool* features, const int* values) {
    if (!features || !values) return;

    g_inv.store(features[DUDL_FEAT_INV]);
    {
        int v = values[DUDL_FEAT_DMG];
        if (v < kDmgMin) v = kDmgMin;
        if (v > kDmgMax) v = kDmgMax;
        g_dmg.store(v);
    }
    {
        int v = values[DUDL_FEAT_SPD];
        if (v < kSpdMin) v = kSpdMin;
        if (v > kSpdMax) v = kSpdMax;
        g_spd.store(v);
    }

    // 兜底：库晚于首帧映射时，这里补一次
    if (!g_libReady.load() && isLibraryLoaded(TPL_TARGET_LIB)) {
        InstallFaultGuard();
        g_libReady.store(true);
        LOGI(TPL_LOG " lib ready (via Tick fallback)");
    }
    SyncHooks();

    // ★ 禁止在此 SafeProbe / 扫堆 / 遍历对象 / 逐对象写（Tick 频率高，代价爆炸）
}

void Dudl_ForceClear() {
    g_inv.store(false);
    g_dmg.store(kDmgMin);
    g_spd.store(kSpdMin);
    g_reenter.store(false);
}
