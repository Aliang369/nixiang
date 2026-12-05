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
//        → Dobby hook：本游戏只走 RVA + 序言校验（libSrc 无可依赖的符号名）
//    字节 patch 改函数 → 默认禁用（E15–E18 死路清单）
// ============================================================================

#include "Zwdzjs2Mod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>

#include <mutex>      // §④ 装钩互斥
#include <setjmp.h>   // §④ sigsetjmp 保护区
#include <signal.h>   // §④ 致命信号兜底

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

#define TPL_LOG "[Zwdzjs2]"
#define TPL_TARGET_LIB "libSrc.so"

// ============================================================================
//  ① 开关与 orig 指针
//     g_libReady = 「库已映射」≠「已挂钩」；全开关关闭时应当保持 0 个 hook。
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_sun{false};
static std::atomic<bool> g_noCd{false};
static std::atomic<bool> g_antiHackHooked{false};
static std::atomic<bool> g_reenter{false};

typedef int (*LuaCFunction_t)(void* luaState);
typedef void (*ObjectCall_t)(void* self);
typedef void (*BoardDraw_t)(void* self, void* arg);
typedef void* (*ToluaToUserType_t)(void* luaState, int index, const char* type);

static LuaCFunction_t g_origSetCooldown = nullptr;
static LuaCFunction_t g_origGetPacketCd = nullptr;
static LuaCFunction_t g_origGetStartCd = nullptr;
static ObjectCall_t g_origCdStartReal = nullptr;
static BoardDraw_t g_origBoardDraw = nullptr;
static ObjectCall_t g_origCdReady = nullptr;
static int (*g_origAntiHack)() = nullptr;
static ToluaToUserType_t g_toluaToUserType = nullptr;

// ============================================================================
//  ② 字段偏移与 RVA
//     来源：官方/斌哥 libSrc.so SHA-256 一致；RVA 与指令指纹见静态分析文档。
// ============================================================================
enum : size_t {
    kOffSunEncoded = 0x32c,       // 无限阳光写入值
    kOffSunSeed = 0x330,          // 斌哥实现读取的原始种子
    kOffReadyFlag = 0x248,        // 放置 ready
    kOffCdNow = 0x1b4,            // 当前冷却
    kOffCdBase = 0x1b0,           // 基准冷却
    kOffCdAux = 0x1b8,            // cd_start 清零的伴随字段
    kOffLuaCdA = 0x38,            // Lua setter/getter 对应字段
    kOffLuaCdB = 0x3c,
};

// ============================================================================
//  ③ 安全助手（防闪退核心；新代码禁止绕开它们裸读写内存）
// ============================================================================
static bool OkRange(void* obj, size_t off, size_t len) {
    if (!obj) return false;
    uintptr_t addr = reinterpret_cast<uintptr_t>(obj) + off;
    if (addr < reinterpret_cast<uintptr_t>(obj)) return false;
    return Il2Cpp::IsReadableRange(addr, len);
}

static void SafeWriteI32(void* obj, size_t off, int32_t v) {
    if (!OkRange(obj, off, sizeof(int32_t))) return;
    Il2Cpp::WriteI32(obj, off, v);
}

static void SafeWriteF32(void* obj, size_t off, float v) {
    if (!OkRange(obj, off, sizeof(float))) return;
    Il2Cpp::WriteF32(obj, off, v);
}

static void SafeWriteU8(void* obj, size_t off, uint8_t v) {
    if (!OkRange(obj, off, sizeof(uint8_t))) return;
    Il2Cpp::WriteU8(obj, off, v);
}

static int32_t SafeReadI32(void* obj, size_t off, int32_t defv) {
    if (!OkRange(obj, off, sizeof(int32_t))) return defv;
    return Il2Cpp::ReadI32(obj, off);
}

static float SafeReadF32(void* obj, size_t off, float defv) {
    if (!OkRange(obj, off, sizeof(float))) return defv;
    return Il2Cpp::ReadF32(obj, off);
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

static bool HookAtRva(const char* tag, uintptr_t rva, uint32_t expectInsn,
                      void* hook, void** orig) {
    void* va = FileOffToVa(TPL_TARGET_LIB, rva);
    if (!va) {
        LOGW(TPL_LOG " %s rva 0x%lX not in RX — fail closed", tag, (unsigned long)rva);
        return false;
    }
    if (expectInsn) {
        uint32_t got = 0;
        if (!ReadU32Guarded(tag, va, &got)) return false;   // 读序言也走保护区
        if (got == 0 || got == 0xFFFFFFFFu || got != expectInsn) {
            LOGW(TPL_LOG " %s rva drift got=0x%08X want=0x%08X — fail closed",
                 tag, got, expectInsn);
            return false;
        }
    }
    if (!DobbyHookGuarded(tag, va, hook, orig)) {
        LOGW(TPL_LOG " %s dobby fail @rva 0x%lX", tag, (unsigned long)rva);
        return false;
    }
    LOGI(TPL_LOG " %s hooked @rva 0x%lX", tag, (unsigned long)rva);
    return true;
}

struct HookSlot {
    const char* tag;
    uintptr_t   rva;
    uint32_t    expectInsn;
    void*       hookFn;
    void**      origPtr;
};

// 幂等安装（防同址双 Dobby 叠钩 SIGSEGV）；本作只允许静态指纹命中的 RVA。
static bool HookSlotInstall(const HookSlot& s) {
    if (s.origPtr && *s.origPtr) return true;
    return s.rva && HookAtRva(s.tag, s.rva, s.expectInsn, s.hookFn, s.origPtr);
}

// ============================================================================
//  ⑥ hook 函数与挂点表
//     铁律：一个具体方法一个槽；绝不 hook 共享 invoke 入口。
// ============================================================================
static void ClearLuaCooldown(void* luaState) {
    if (!g_noCd.load() || !luaState || !g_toluaToUserType) return;
    void* self = g_toluaToUserType(luaState, 1, nullptr);
    if (!self) return;
    SafeWriteI32(self, kOffLuaCdA, 0);
    SafeWriteI32(self, kOffLuaCdB, 0);
}

// 斌哥 w_set_cooldown / w_get_packet_cd / w_get_start_cd 的等价语义：
// 开关开时先把 Lua userdata 对应的冷却字段清零，再走原函数。
static int Hooked_SetCooldown(void* luaState) {
    ClearLuaCooldown(luaState);
    return g_origSetCooldown ? g_origSetCooldown(luaState) : 0;
}

static int Hooked_GetPacketCd(void* luaState) {
    ClearLuaCooldown(luaState);
    return g_origGetPacketCd ? g_origGetPacketCd(luaState) : 0;
}

static int Hooked_GetStartCd(void* luaState) {
    ClearLuaCooldown(luaState);
    return g_origGetStartCd ? g_origGetStartCd(luaState) : 0;
}

// 斌哥 w_cd_start_real：先走原函数，再把 0x1b4/0x1b8 清零。
static void Hooked_CdStartReal(void* self) {
    if (g_origCdStartReal) g_origCdStartReal(self);
    if (!g_noCd.load() || !self) return;
    SafeWriteI32(self, kOffCdNow, 0);
    SafeWriteU8(self, kOffCdAux, 0);
}

// 斌哥 hook_board_draw：阳光值不是固定 9000，而是对 0x330 种子做 XOR/旋转。
static uint32_t RotateLeft32(uint32_t v, uint32_t n) {
    n &= 31u;
    if (n == 0) return v;
    return (v << n) | (v >> (32u - n));
}

static void Hooked_BoardDraw(void* self, void* arg) {
    if (g_sun.load() && self && !g_reenter.load()) {
        g_reenter.store(true);
        int32_t seed = SafeReadI32(self, kOffSunSeed, 0);
        uint32_t value = static_cast<uint32_t>(seed) ^ 0x2328u;
        uint32_t rot = static_cast<uint32_t>(seed) & 31u;
        if (rot != 0) value = RotateLeft32(value, rot);
        SafeWriteI32(self, kOffSunEncoded, static_cast<int32_t>(value));
        g_reenter.store(false);
    }
    if (g_origBoardDraw) g_origBoardDraw(self, arg);
}

// 斌哥 hook_cd_ready_direct：先置 ready，再把当前冷却压到基准以下。
static void Hooked_CdReady(void* self) {
    if (g_noCd.load() && self && !g_reenter.load()) {
        g_reenter.store(true);
        SafeWriteU8(self, kOffReadyFlag, 1);
        float now = SafeReadF32(self, kOffCdNow, 0.0f);
        float base = SafeReadF32(self, kOffCdBase, 0.0f);
        if (now > base) SafeWriteF32(self, kOffCdNow, base - 1.0f);
        g_reenter.store(false);
    }
    if (g_origCdReady) g_origCdReady(self);
}

// 0x586074c 的原始行为是读取 PackageInfo 签名并命中白名单；这里直接返回 0，
// 与静态分析中的正常路径一致。该函数不使用 x0，不能按普通实例方法转发。
static int Hooked_AntiHack() {
    return 0;
}

static const HookSlot kSlots[] = {
    {"set_cooldown", 0x551cf88, 0xd10143ff,
     (void*)Hooked_SetCooldown, (void**)&g_origSetCooldown},
    {"get_packet_cd", 0x551cf30, 0xa9be7bfd,
     (void*)Hooked_GetPacketCd, (void**)&g_origGetPacketCd},
    {"get_start_cd", 0x551d044, 0xa9be7bfd,
     (void*)Hooked_GetStartCd, (void**)&g_origGetStartCd},
    {"cd_start_real", 0x4316ae4, 0xd10143ff,
     (void*)Hooked_CdStartReal, (void**)&g_origCdStartReal},
    {"board_draw", 0x2406be0, 0xa914fbfd,
     (void*)Hooked_BoardDraw, (void**)&g_origBoardDraw},
    {"cd_ready", 0x4316da0, 0xa9be7bfd,
     (void*)Hooked_CdReady, (void**)&g_origCdReady},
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
    return g_sun.load() || g_noCd.load();
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!AnyFeatureOn()) return;                        // 全关：不装、也不卸载
    if (g_installedCount.load() >= kSlotsCount) return; // 快路径：已装齐

    std::lock_guard<std::mutex> lk(g_installMutex);     // ★ 串行化，防并发双挂
    if (g_installedCount.load() >= kSlotsCount) return; // double-check
    g_installedCount.store(InstallBattleHooks());
}

static bool InstallAntiHackOnce() {
    if (g_antiHackHooked.load()) return true;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_antiHackHooked.load()) return true;

    g_lastFatal = false;
    if (!HookAtRva("anti_hack", 0x586074c, 0xa9be7bfd,
                   (void*)Hooked_AntiHack, (void**)&g_origAntiHack)) {
        LOGW(TPL_LOG " anti_hack not installed (will retry via Tick)");
        return false;
    }
    g_antiHackHooked.store(true);
    LOGI(TPL_LOG " anti_hack armed @rva 0x586074c");
    return true;
}

// ============================================================================
//  ⑧ 对外接口（ModEntry.h 注册表契约，签名不可改）
// ============================================================================
bool Zwdzjs2_TryInit(JavaVM* /*vm*/) {
    if (g_libReady.load() && g_antiHackHooked.load()) return true;
    if (!isLibraryLoaded(TPL_TARGET_LIB)) return false;

    InstallFaultGuard();          // §④ 先装兜底，再装钩
    if (!g_toluaToUserType) {
        g_toluaToUserType = reinterpret_cast<ToluaToUserType_t>(
            dlsym(RTLD_DEFAULT, "tolua_tousertype"));
        if (!g_toluaToUserType) {
            LOGW(TPL_LOG " tolua_tousertype missing; no-CD Lua hooks degrade");
        }
    }
    g_libReady.store(true);
    InstallAntiHackOnce();
    SyncHooks();                  // 已 ON 的开关立即装；全关保持 0 hook
    LOGI(TPL_LOG " lib ready (anti=%d, lazy hooks)",
         g_antiHackHooked.load() ? 1 : 0);
    return g_antiHackHooked.load();
}

bool Zwdzjs2_IsReady() {
    return g_libReady.load() && g_antiHackHooked.load();
}

void Zwdzjs2_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case ZWDZJS2_FEAT_SUN: g_sun.store(enabled); break;
        case ZWDZJS2_FEAT_CD: g_noCd.store(enabled); break;
        default: break;
    }
    SyncHooks();
}

void Zwdzjs2_OnValueChanged(int /*featNum*/, int /*value*/) {
    // 滑块类功能在此钳制并存入原子量（语义：1 = 关闭）
}

void Zwdzjs2_Tick(const bool* features, const int* /*values*/) {
    if (!features) return;

    g_sun.store(features[ZWDZJS2_FEAT_SUN]);
    g_noCd.store(features[ZWDZJS2_FEAT_CD]);

    // 兜底：库晚于首帧映射时，这里补一次
    if ((!g_libReady.load() || !g_antiHackHooked.load()) &&
        isLibraryLoaded(TPL_TARGET_LIB)) {
        InstallFaultGuard();
        if (!g_toluaToUserType) {
            g_toluaToUserType = reinterpret_cast<ToluaToUserType_t>(
                dlsym(RTLD_DEFAULT, "tolua_tousertype"));
        }
        g_libReady.store(true);
        InstallAntiHackOnce();
        LOGI(TPL_LOG " lib ready via Tick (anti=%d)",
             g_antiHackHooked.load() ? 1 : 0);
    }
    SyncHooks();

    // ★ 禁止在此 SafeProbe / 扫堆 / 遍历对象 / 逐对象写（Tick 频率高，代价爆炸）
}

void Zwdzjs2_ForceClear() {
    g_sun.store(false);
    g_noCd.store(false);
    g_reenter.store(false);
}
