// ============================================================================
//  星光菜单游戏模块 — 霓虹深渊2（定制）(nhsy2-dz / com.veewo.neonabyss2 TapTap 渠道)
//
//  引擎：Unity 6000.0.73f1 / IL2CPP metadata v31 / libil2cpp.so
//  保护：心动 themis + global-metadata 磁盘加密 + so dynsym strtab 加密
//        ⇒ 静态 RVA 不可得 ⇒ 本模块**全部按名挂点**（HookByName）
//        证据：活进程 /proc/PID/mem 中 base+0x3410d0 的 strtab 已解密，
//              含 241 个 il2cpp_* 符号（il2cpp_class_from_name 等），
//              且游戏自身 libunity.so 亦走 dlsym 取 il2cpp API。
//
//  ★ 内置防闪退设施是「代码」不是「文档约定」，删任何一节都可能复现历史闪退：
//      默认 0 hook（懒装） / 双路径挂点 / RVA 漂移拒绝 / 幂等安装 /
//      orig 必调 / reenter 防递归 / SafeWrite 校验写 / 类名缓存 / Tick 轻量
//    v3.1 另加三件，见 §④：并发装钩互斥 / 致命信号兜底 / 槽位熔断
//
//  铁律全文：docs/GAME_MOD_GUIDE.md + skill/re-implement/hook-rules.md
// ============================================================================

#include "Nhsy2DzMod.h"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>    // §⑤.1 maps 快照缓冲（malloc；实测本机 6334 条映射，定长数组会截断）
#include <cstring>
#include <chrono>     // §6.5 登录保命：单调毫秒时钟（steady_clock）

#include <mutex>      // §④ 装钩互斥
#include <sys/system_properties.h>   // §r20 诊断分级：setprop debug.starry.il2cpp_diag
#include <setjmp.h>   // §④ sigsetjmp 保护区
#include <signal.h>   // §④ 致命信号兜底
#include <ucontext.h> // §④.4 故障现场取证：uc_mcontext.pc / regs[30] / sp
#include <sys/mman.h> // §⑤.1 极小函数 4 字节挂钩（邻近跳板 mmap/mprotect）
#include <unistd.h>   // §⑤.1 sysconf(_SC_PAGESIZE)
#include <fcntl.h>    // ★r20 /proc/self/clear_refs（soft-dirty 清除）
#include <cstdarg>    // §⑦.6 async_safe 日志护盾：va_list 转发
#include <dlfcn.h>    // §⑦.6 护盾诊断：dladdr 定位「谁喂了坏格式串」
#include <unwind.h>   // §⑦.6 护盾诊断：_Unwind_Backtrace
#include <sys/prctl.h>       // ★r20c §⑦.6h seccomp：PR_SET_NO_NEW_PRIVS
#include <sys/syscall.h>     // ★r20c §⑦.6h seccomp：__NR_seccomp / __NR_exit_group
#include <linux/seccomp.h>   // ★r20c §⑦.6h SECCOMP_SET_MODE_FILTER / RET_LOG / RET_TRAP / TSYNC
#include <linux/filter.h>    // ★r20c §⑦.6h BPF_STMT / BPF_JUMP / sock_filter / sock_fprog
#include <linux/audit.h>     // ★r20c §⑦.6h AUDIT_ARCH_AARCH64
#include <stddef.h>          // ★r20c §⑦.6h offsetof(struct seccomp_data, …)
#ifndef PR_SET_NO_NEW_PRIVS
#define PR_SET_NO_NEW_PRIVS 38   // ★r20c：bionic 老头文件可能没带，补固定值（内核 ABI 不变）
#endif

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;

// 生成器把 [nhsy2] 替换为本游戏标签，日志过滤用 adb logcat -s Mod_Menu
#define TPL_LOG "[nhsy2dz]"

// 注册表模式不依赖 GameConfig.h（legacy 配置中心）
#define TPL_TARGET_LIB sec_lib_il2cpp()

// ============================================================================

// ============================================================================
//  ① 开关与 orig 指针（定制版：仅 4 项功能 无敌/无限跳/武器升级/解锁全部角色）
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_reenter{false};

static std::atomic<bool> g_inv{false};      // 无敌
static std::atomic<bool> g_jump{false};     // 无限跳
static std::atomic<bool> g_wlv{false};      // 武器升级按钮：点过一次即真（只做「装钩放行」用）
static std::atomic<bool> g_chars{false};    // 解锁全部角色（本地门控，可回退）

// 武器升级按钮的跨线程状态
static std::atomic<int>       g_wlvClickPending{0};
static std::atomic<int64_t>   g_wlvClickAtMs{0};
static std::atomic<uintptr_t> g_wlvWeaponInst{0};
static std::atomic<uintptr_t> g_wlvWeaponKlass{0};
static std::atomic<uintptr_t> g_playerState{0};
static void* g_clsPlayerState = nullptr;
static void* g_miAffixTargetWeapon = nullptr;
static void* g_codeAffixTargetWeapon = nullptr;
static void* g_miGunCore = nullptr;
static void* g_codeGunCore = nullptr;
static std::atomic<uint32_t>  g_wlvUpOk{0};
static std::atomic<int32_t>   g_wlvLevel{0};
static std::atomic<int32_t>   g_wlvNeedExp{0};
static std::atomic<int32_t>   g_wlvExp{0};
static std::atomic<int32_t>   g_wlvMaxLevel{9};

// 命中计数（探针）
static std::atomic<uint32_t> g_hitInv{0};
static std::atomic<uint32_t> g_hitJump{0};
static std::atomic<uint32_t> g_hitStd{0};    // 标准版门控命中（角色解锁复用同一批 Std 闸）
static std::atomic<uint32_t> g_hitChar{0};   // 角色解锁命中

// ---- 战斗：orig ----
typedef bool (*DeductHP_t)(void* thiz, void* damage, int32_t count, void* method);
static DeductHP_t g_origHeartsDeduct   = nullptr;   // NEON.Game.Hearts.DeductHP
typedef void (*KillableUpdate_t)(void* thiz, void* method);
static KillableUpdate_t g_origKillableUpdate = nullptr;   // NEON.Game.Killable.Update（武器升级按钮的主线程执行泵）

// ---- 移动 / 跳跃：orig ----
typedef int32_t (*IntGetterI_t)(void* thiz, void* method);
static IntGetterI_t  g_origGetFinalJumpLimit = nullptr;
static IntGetterI_t  g_origGetJumpLimit      = nullptr;

// ---- 武器升级：orig ----
typedef void*   (*UiGetHudWeapon_t)(void* thiz, void* method);
typedef void    (*UiRefreshSoulExp_t)(void* thiz, void* weapon, void* method);
typedef void    (*UiVoid0_t)(void* thiz, void* method);
typedef void    (*WlvLevelUpWeapon_t)(void* thiz, int32_t a, int32_t b, void* method);

typedef void    (*WlvEnsure_t)(void* thiz, void* method);
typedef void    (*WlvChanged_t)(void* thiz, void* weapon, int32_t newLevel, int32_t needExp,
                                int32_t exp, void* showTip, void* method);
typedef int32_t (*WlvIntGetter0_t)(void* thiz, void* method);
typedef int32_t (*WlvReqNext_t)(void* thiz, void* actor, int32_t level, void* method);

static WlvEnsure_t        g_origWlvEnsure        = nullptr;
static WlvChanged_t       g_origWlvChanged       = nullptr;
static WlvIntGetter0_t    g_origWlvMaxLevel      = nullptr;
static UiGetHudWeapon_t   g_origUiGetHudWeapon   = nullptr;
static UiRefreshSoulExp_t g_origUiRefreshSoulExp = nullptr;
static UiVoid0_t          g_origUiOnEnable       = nullptr;
static UiVoid0_t          g_origUiStart          = nullptr;
static WlvReqNext_t       g_origWlvReqNext       = nullptr;
static WlvLevelUpWeapon_t g_origWlvLevelUpWeapon = nullptr;
static void WlvTryExecuteClick();
static void* WlvResolveWeaponNow();
static void* WlvClassOf(void* obj);
static const char* WlvKlassNameOf(void* klass);

// ---- 标准版 / 角色解锁：orig ----
typedef bool (*StdGate0_t)(void* method);
typedef bool (*StdGate1_t)(intptr_t a0, void* method);
typedef int32_t (*StdEval0_t)(void* method);
typedef int32_t (*StdEval2_t)(intptr_t a0, intptr_t a1, void* method);


// 字段偏移
static std::atomic<size_t> g_offHeartsInv{0};
static std::atomic<size_t> g_offHeartsUnkill{0};
static std::atomic<size_t> g_offFullGameUnlocked{0};
static std::atomic<size_t> g_offLegacyStdOwned{0};
static std::atomic<size_t> g_offStdDlcOwned{0};

// 类指针缓存
static void* g_clsHearts      = nullptr;
static void* g_clsFirearms    = nullptr;
static void* g_miWlvLevelUpWeapon = nullptr;
static void* g_clsUiWeaponLevel = nullptr;
static void* g_miUiGetHudWeapon = nullptr;
static std::atomic<uintptr_t> g_uiWeaponLevelInst{0};
static void* g_clsLoginSvc    = nullptr;

// 枚举字面量 StandardEditionAccessResult.Allowed
static std::atomic<int> g_allowedEnum{1};

// ============================================================================
//  ② 资源给量常量（已随资源功能删除，保留定义避免编译引用；未使用）
// ============================================================================
// static const int kInfiniteAmount = 9999;


// ============================================================================
static bool OkPtr(void* p) { return p && Il2Cpp::IsValidHeapPtr(p); }

// 裸地址读取（MethodInfo / 代码段用；调用方必须在 Guarded* 保护区内使用）
static bool SafeReadU32Raw(uintptr_t addr, uint32_t* out) {
    if (!addr || !out) return false;
    *out = *reinterpret_cast<volatile uint32_t*>(addr);
    return true;
}
static bool SafeReadI32Raw(uintptr_t addr, int32_t* out) {
    if (!addr || !out) return false;
    *out = *reinterpret_cast<volatile int32_t*>(addr);
    return true;
}
static bool SafeReadU64Raw(uintptr_t addr, uintptr_t* out) {
    if (!addr || !out) return false;
    *out = *reinterpret_cast<volatile uintptr_t*>(addr);
    return true;
}

static void SafeWriteI32(void* obj, size_t off, int32_t v) {
    if (!OkPtr(obj) || !off) return;
    Il2Cpp::WriteI32(obj, off, v);
}

static void SafeWriteF32(void* obj, size_t off, float v) {
    if (!OkPtr(obj) || !off) return;
    Il2Cpp::WriteF32(obj, off, v);
}

static void SafeWriteU8(void* obj, size_t off, uint8_t v) {
    if (!OkPtr(obj) || !off) return;
    Il2Cpp::WriteU8(obj, off, v);
}

static int32_t SafeReadI32(void* obj, size_t off, int32_t defv) {
    if (!OkPtr(obj) || !off) return defv;
    return Il2Cpp::ReadI32(obj, off);
}

static float SafeReadF32(void* obj, size_t off, float defv) {
    if (!OkPtr(obj) || !off) return defv;
    return Il2Cpp::ReadF32(obj, off);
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
//  ④ 并发 + 致命信号兜底 + 槽位熔断（v3.1，来自疾风骑士 60.0.1 实战）
//     三段真实事故：并发装钩竞态 / Dobby 内部 SIGSEGV 接不住 / 反复炸槽位
// ============================================================================

// ---- 4.1 互斥：装钩串行 ----
static std::mutex g_installMutex;   // 保护「装钩全过程」，只在 SyncHooks 里取
static std::mutex g_guardMutex;     // 只保护一次性「安装信号处理器」动作

// ---- 4.1b r27 最小化二分开关（定义见 §④ 前部；此处只放读取，任何地方都能问） ----
static int SafeMask() {
    static int cached = -1;
    if (cached >= 0) return cached;
    char b[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.nhsy2_safemask", b);
    /* ★r27 定案（真机二分，vc646）：**默认 4 = 关掉 ReProtectExecPages**。
     *  bisect 结果：mask=28（守护线程开、reprotect 关）稳；mask=24（开 reprotect）⇒ 必进
     *  themis 崩溃处理器无限递归风暴。即「每 500 ms 对 rwx 代码页做 mprotect(R-X)」这个小动作
     *  在本版被判定为篡改。它是 r20 的辅助手段（防 themis 回改页权限），本版代价远大于收益 ⇒ 默认关。 */
    int v = (n > 0) ? atoi(b) : 4;
    if (v < 0) v = 0;
    if (v > 31) v = 31;
    cached = v;
    return cached;
}

// ---- 4.2 本线程故障态（thread_local：hook 体在多线程并发） ----
static thread_local volatile sig_atomic_t   t_inGuard    = 0;
static thread_local volatile sig_atomic_t   t_faultDepth = 0;
static thread_local volatile int            t_faultSig   = 0;
static thread_local volatile void*          t_faultAddr  = nullptr;
//  ★ r16：故障现场（定位用）。旧版只存了 si_addr，拿不到 PC/LR ⇒ 真机上只能看到
//  THEMIS 转发后那张「二次故障」tombstone（其 memcpy 用的还是垃圾上下文，272 字节）。
static thread_local volatile uintptr_t      t_faultPc    = 0;
static thread_local volatile uintptr_t      t_faultLr    = 0;
static thread_local volatile uintptr_t      t_faultSp    = 0;
//  ★ r16：保护区**栈顶** jmp_buf。旧实现只有一个全局 t_faultJmp，嵌套调用互相覆盖
//  （§⑦ 注释里记过：内层 RunGuarded 已返回后再来信号，siglongjmp 会跳到失效帧 ⇒ 栈毁）。
//  现在每次进入保护区都在**调用方自己**的栈上开一个 buf，用 t_jmpTop 串成栈：信号永远
//  longjmp 到最内层仍然有效的那一个。
static thread_local sigjmp_buf*             t_jmpTop     = nullptr;

// 备用信号栈（SIGSEGV 时原栈可能已不可用）；64KB/线程
static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;

// ---- 4.3 被链式接管的旧处理器 ----
static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::atomic<bool> g_guardArmed{false};
static bool g_lastFatal = false;   // 只在 g_installMutex 保护下读写

// ---- 4.4a 未捕获崩溃现场采集（★r24 防闪退：兜底之外的「取证兜底」）----
//  保护区内的故障会被就地吞掉（GuardedOr/FS_GUARDED）；但保护区**外**的故障（我们没预料到的
//  野读、线程栈溢出、Dobby 迁移指令异常…）必须链给系统 ⇒ 进程仍会死。死了也要留下可归因的证据：
//  处理器里只做「写定长环 + 一次 __android_log_print（纯整数，不 snprintf 任何字符串）」，绝不
//  fopen/malloc/递归加锁 —— 那些在信号上下文里会二次崩。
struct UncaughtFaultRec {
    int      sig;
    int      tid;
    uintptr_t addr, pc, lr, sp;
};
static UncaughtFaultRec g_ucFaults[8];
static std::atomic<uint32_t> g_ucFaultW{0};   // 写序号（>1 轮时环形覆盖）
static std::atomic<uint32_t> g_ucFaultFlushed{0};

static void RecordUncaughtFault(int sig, siginfo_t* si, void* uc) {
    const uint32_t idx = g_ucFaultW.fetch_add(1, std::memory_order_acq_rel);
    UncaughtFaultRec* r = &g_ucFaults[idx & 7u];
    r->sig  = sig;
    r->tid  = (int)syscall(__NR_gettid);
    r->addr = si ? (uintptr_t)si->si_addr : 0;
    if (uc) {
        const ucontext_t* u = static_cast<const ucontext_t*>(uc);
        r->pc = (uintptr_t)u->uc_mcontext.pc;
        r->lr = (uintptr_t)u->uc_mcontext.regs[30];
        r->sp = (uintptr_t)u->uc_mcontext.sp;
    } else {
        r->pc = r->lr = r->sp = 0;
    }
    // 唯一一次异步上下文日志：只打整数（走 Logger.h 的 LOGE 宏，底层同为 __android_log_print，
    // 内部只写 socket、不做堆分配；用宏而不是裸调，是为了过 check_release_clean 的「裸日志」门禁）
    LOGE(TPL_LOG " ★未捕获崩溃现场 sig=%d tid=%d addr=%p pc=%p lr=%p sp=%p"
                 "（保护区外故障：已落环，随后按系统默认链继续）",
         r->sig, r->tid, (void*)r->addr, (void*)r->pc, (void*)r->lr, (void*)r->sp);
}

// ---- 4.4 故障处理器 ----
static void TplFaultHandler(int sig, siginfo_t* si, void* uc) {
    if (t_inGuard && t_jmpTop) {
        if (++t_faultDepth > 4) {
            signal(sig, SIG_DFL);
            raise(sig);
            return;
        }
        t_faultSig  = sig;
        t_faultAddr = si ? si->si_addr : nullptr;
        //  ★ r16：把故障现场一起带走。真机上 THEMIS 会把原始崩溃吞掉（只留一张「转发后
        //  二次故障」的系统 tombstone，里面 memcpy 用的还是垃圾上下文），第一现场永远查不到，
        //  所以必须在处理器里自己落 PC/LR/SP —— 这是唯一能定位「游戏内部哪条指令崩」的机会。
        if (uc) {
            const ucontext_t* u = static_cast<const ucontext_t*>(uc);
            t_faultPc = (uintptr_t)u->uc_mcontext.pc;
            t_faultLr = (uintptr_t)u->uc_mcontext.regs[30];
            t_faultSp = (uintptr_t)u->uc_mcontext.sp;
        } else {
            t_faultPc = t_faultLr = t_faultSp = 0;
        }
        siglongjmp(*t_jmpTop, 1);   // 永不返回（跳到最内层仍然有效的保护区）
    }

    RecordUncaughtFault(sig, si, uc);      // ★r24：保护区外 ⇒ 先取证，再照原样链给系统

    const struct sigaction* old = (sig == SIGSEGV) ? &g_oldSegv
                               : (sig == SIGBUS)  ? &g_oldBus
                                                  : &g_oldIll;
    if (old->sa_sigaction && old->sa_sigaction != TplFaultHandler) {
        old->sa_sigaction(sig, si, uc);   // ★ r16：透传真上下文（旧版传 nullptr，下游只能拿到垃圾）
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

// ---- 4.6b 周期性抢回信号链头位（★r24 关键）----
//  问题（真机 vc646 实测）：Android 的 sigaction 是**链式**的，后注册者排在链头。
//  libthemis-v8 在我们之后才装载并注册它自己的 SIGSEGV 处理器 ⇒ 我们所有「故意造一次
//  可恢复故障」的探针（SafeProbe/SelfProbe）都会先落到 themis 的处理器里，而它本版的
//  处理器自己要 pthread_mutex_lock 一个失效的锁 ⇒ SEGV_ACCERR ⇒ 再进 sigchain ⇒
//  **无限递归风暴**（实测 20 万~166 万帧，进程必死）。
//  对策：守护线程每拍重装一次我们的处理器（只换 handler，不覆盖 g_old*），保持我们在链头；
//  探针故障仍由我们 longjmp 收回，themis 根本看不到。
static void RearmFaultGuard() {
    if (!g_guardArmed.load()) return;
    struct sigaction cur;
    memset(&cur, 0, sizeof(cur));
    if (sigaction(SIGSEGV, nullptr, &cur) != 0) return;
    if (cur.sa_sigaction == TplFaultHandler) return;      // 已在链头，什么都不做
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = TplFaultHandler;
    sa.sa_flags     = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    struct sigaction prev;
    memset(&prev, 0, sizeof(prev));
    if (sigaction(SIGSEGV, &sa, &prev) != 0) return;
    sigaction(SIGBUS, &sa, nullptr);
    sigaction(SIGILL, &sa, nullptr);
    /* 注意：**不覆盖 g_oldSegv/g_oldBus/g_oldIll** —— 那三个是「首次安装时排在我们前面的
     * 处理器」，是我们的链式回退目标。这里只是把自己挪回链头，捕获到的 prev 仅用于日志。 */
    static std::atomic<int> rn{0};
    const int k = rn.fetch_add(1) + 1;
    if (k <= 8)
        LOGW(TPL_LOG " fault guard 抢回链头 #%d：被顶掉的是 %p（探针故障不再落到它们手里）",
             k, (void*)prev.sa_sigaction);
}

// ---- 4.7 保护区包装器 ----
static int DiagLevel();   // ★r20 前置声明（定义见 §④ 段 EnsureApi 上方）
/* ★r20 诊断补丁闸：按 tag 逐类放行，用于判定「哪一类代码补丁触发 ~3.8 s 后的干净退出」。
 *   L≤4 全禁；L5 只放 libc 日志护盾；L6 再加登录保命钩；L7（默认）全放；
 *   L8 = 只放 libc 护盾 + `Inv_DeductHP`（Hearts.DeductHP，**与启动路径完全无关**的单个玩法方法）
 *        —— 用于区分「全局定时完整性校验」与「钩坏启动路径」：只挂它仍退 ⇒ 定时校验。 */
static bool DiagAllowPatch(const char* tag) {
    const int L = DiagLevel();
    if (L == 9) return false;               // L9：全禁补丁，只做「同值写」判决实验
    if (L >= 7 && L != 8) return true;
    if (L <= 4) return false;
    if (!tag) return false;
    if (strcmp(tag, "asf.shield") == 0) return true;
    if (L == 5) return false;
    if (L == 8) return strcmp(tag, "Inv_DeductHP") == 0;
    return strncmp(tag, "Login_", 6) == 0;
}
static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    if (!DiagAllowPatch(tag)) {
        LOGW(TPL_LOG " diag L%d：跳过 Dobby 装钩 %s", DiagLevel(), tag);
        return false;
    }
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    sigjmp_buf  buf;                        // ★ r16：本函数**自己的**帧，穿成保护区栈
    sigjmp_buf* prev = t_jmpTop;
    t_jmpTop = &buf;
    if (sigsetjmp(buf, 1) == 0) {
        t_inGuard = 1;
        int rc = DobbyHook(target, hook, orig);
        t_inGuard = 0;
        t_jmpTop  = prev;                   // ★ 返回前必须还栈，否则信号会跳到失效帧
        if (rc != 0) {
            LOGW(TPL_LOG " %s dobby fail rc=%d", tag, rc);
            return false;
        }
        return true;
    }
    t_inGuard = 0;
    t_jmpTop  = prev;
    g_lastFatal = true;
    LOGW(TPL_LOG " %s dobby SIG(%d) @%p — 槽位熔断，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    if (orig) *orig = nullptr;   // ★ 必须清掉可能被半写的 orig
    return false;
}

static bool ReadU32Guarded(const char* tag, const void* p, uint32_t* out) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    sigjmp_buf  buf;
    sigjmp_buf* prev = t_jmpTop;
    t_jmpTop = &buf;
    if (sigsetjmp(buf, 1) == 0) {
        t_inGuard = 1;
        *out = *reinterpret_cast<const volatile uint32_t*>(p);
        t_inGuard = 0;
        t_jmpTop  = prev;
        return true;
    }
    t_inGuard = 0;
    t_jmpTop  = prev;
    LOGW(TPL_LOG " %s prologue read SIG(%d) @%p — 跳过该槽位",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

static bool RunGuarded(const char* tag, void (*fn)(void*), void* arg) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    sigjmp_buf  buf;
    sigjmp_buf* prev = t_jmpTop;
    t_jmpTop = &buf;
    if (sigsetjmp(buf, 1) == 0) {
        t_inGuard = 1;
        fn(arg);
        t_inGuard = 0;
        t_jmpTop  = prev;
        return true;
    }
    t_inGuard = 0;
    t_jmpTop  = prev;
    LOGW(TPL_LOG " %s 回调内 SIG(%d) @%p — 已吞掉，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

// ---- 4.8 故障定位：把绝对地址写成「库名+偏移」（★ r16 新增）----
//  只读 /proc/self/maps，普通上下文调用（不在信号处理器里），安全。
//  偏移基准取该模块**最低**的一段映射起始（＝装载基址），所以 `库名+0x…` 里的数字
//  可以直接和静态反汇编（capstone 的 vaddr / RVA）对齐比对。
static void ModOff(uintptr_t addr, char* out, size_t cap) {
    if (!out || !cap) return;
    out[0] = '\0';
    if (!addr) { std::snprintf(out, cap, "-"); return; }
    FILE* f = std::fopen("/proc/self/maps", "re");
    if (!f) { std::snprintf(out, cap, "%p", (void*)addr); return; }

    char      line[320];
    char      hitPath[192] = {0};
    uintptr_t hitLo = 0;
    bool      hit    = false;
    uintptr_t minLo  = 0;
    bool      minSet = false;
    while (std::fgets(line, sizeof(line), f)) {
        unsigned long lo = 0, hi = 0;
        char perms[8] = {0}, path[200] = {0};
        if (std::sscanf(line, "%lx-%lx %7s %*s %*s %*s %199s", &lo, &hi, perms, path) < 3) continue;
        if (!hit && addr >= (uintptr_t)lo && addr < (uintptr_t)hi) {
            hit = true; hitLo = (uintptr_t)lo;
            std::snprintf(hitPath, sizeof(hitPath), "%s", path);
        }
        // 同一模块的最低映射（用于算装载基址）：无 path 的匿名段不参与
        if (path[0] == '/' && !minSet) { /* 占位：下面按需覆盖 */ }
        if (path[0] == '/' && hitPath[0] == '/' && std::strcmp(path, hitPath) == 0) {
            if (!minSet || (uintptr_t)lo < minLo) { minLo = (uintptr_t)lo; minSet = true; }
        }
    }
    std::fclose(f);

    if (!hit)            { std::snprintf(out, cap, "%p", (void*)addr); return; }
    if (hitPath[0] != '/') { std::snprintf(out, cap, "[anon]+0x%zx", (size_t)(addr - hitLo)); return; }
    const char* base = std::strrchr(hitPath, '/');
    base = base ? base + 1 : hitPath;
    const uintptr_t ref = (minSet && minLo && minLo <= addr) ? minLo : hitLo;
    std::snprintf(out, cap, "%s+0x%zx", base, (size_t)(addr - ref));
}

//  故障已就地拦下 ⇒ 落一行带 PC/LR 的定位日志（★ r16：r11–r15 的 0xb8 崩溃之所以
//  始终查不出「游戏内部哪条指令崩」，就是因为原始现场被 THEMIS 吞掉、我们也没自己取证）。
static void LogGuardFault(const char* tag) {
    char pc[128], lr[128];
    ModOff((uintptr_t)t_faultPc, pc, sizeof(pc));
    ModOff((uintptr_t)t_faultLr, lr, sizeof(lr));
    LOGW(TPL_LOG " ★原函数崩溃已拦下 %s SIG(%d) pc=%s lr=%s sp=%p addr=%p"
                 " —— 就地吞掉：游戏不闪退，本次按「未生效」处理",
         tag, (int)t_faultSig, pc, lr, (void*)t_faultSp, (void*)t_faultAddr);
}

// ---- 4.9 调原函数保护区（★ r16）----
//  用法：  bool ok = false; T r = 安全默认值;
//          FS_GUARDED("orig.X", ok, { r = g_origX(a, b); });
//          if (!ok) { 用 r 的默认值 }
//  语义：正常 ⇒ ok=true；原函数内部炸了 ⇒ ok=false（调用方给安全返回值），
//        现场 PC/LR/SP 落盘。这样「游戏自己在我们调进去的链上崩」既不会带走进程，
//        又能一次拿到定位（不用再靠 THEMIS 那张二次故障 tombstone）。
#define FS_GUARDED(tag, okvar, ...)                                          \
    do {                                                                     \
        ArmFaultGuardForThread();                                            \
        t_faultDepth = 0;                                                    \
        sigjmp_buf _fsbuf;                                                   \
        sigjmp_buf* _fsprev = t_jmpTop;                                      \
        t_jmpTop = &_fsbuf;                                                  \
        if (sigsetjmp(_fsbuf, 1) == 0) {                                     \
            t_inGuard = 1;                                                   \
            __VA_ARGS__;                                                     \
            t_inGuard = 0;                                                   \
            t_jmpTop  = _fsprev;                                             \
            (okvar)   = true;                                                \
        } else {                                                             \
            t_inGuard = 0;                                                   \
            t_jmpTop  = _fsprev;                                             \
            LogGuardFault(tag);                                              \
            (okvar)   = false;                                               \
        }                                                                    \
    } while (0)

// ---- 4.9b 调 orig 的「带回退值」包装（★r24 防闪退兜底）----
//  §④ 骨架的 FS_GUARDED 只覆盖了 r11–r16 出过事的几处（伤害/Killable 链）；
//  其余 40+ 个 hook 体仍是裸调 orig：一旦游戏原函数在我们这一跳里崩（我们改过实参、
//  或该机型对象形态不同），t_inGuard==0 ⇒ 信号直接链给 ART ⇒ **进程闪退**。
//  这里把「调 orig」统一收口成 6 行模板：正常返回原值，崩了则记一行定位日志并回退到
//  调用方给的**安全默认值**（比例键 0/false/nullptr），进程继续跑。
//  代价：每次多一次 sigsetjmp（arm64 ~10–20 ns），只在被挂钩的方法上付出。
template <typename R, typename F>
static R GuardedOr(const char* tag, R defv, F&& body) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    sigjmp_buf  buf;
    sigjmp_buf* prev = t_jmpTop;
    t_jmpTop = &buf;
    if (sigsetjmp(buf, 1) == 0) {
        t_inGuard = 1;
        R v = body();
        t_inGuard = 0;
        t_jmpTop  = prev;
        return v;
    }
    t_inGuard = 0;
    t_jmpTop  = prev;
    LogGuardFault(tag);
    return defv;
}

template <typename F>
static bool GuardedVoid(const char* tag, F&& body) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    sigjmp_buf  buf;
    sigjmp_buf* prev = t_jmpTop;
    t_jmpTop = &buf;
    if (sigsetjmp(buf, 1) == 0) {
        t_inGuard = 1;
        body();
        t_inGuard = 0;
        t_jmpTop  = prev;
        return true;
    }
    t_inGuard = 0;
    t_jmpTop  = prev;
    LogGuardFault(tag);
    return false;
}


// ---- 4.8 槽位熔断 ----
//  ★ 2026-10-12（r8c 根因）：kSlotsMax 必须 ≥ kSlotsCount。原来写死 64，而
//   表已扩到 66 ⇒ 循环 `i < kSlotsCount && i < kSlotsMax` 在 i=64 处静默截断，
//   最后两槽（Res_UseCrystal / Res_SpriteAtk）**从未被尝试安装**，日志里既没有
//   probe 也没有 skip、也没进 dead ⇒ 「无限水晶没效果」而查不出原因（真机证据：
//   install pass: ok=61 dead=0/66、probe 行 64 条主表 + 6 条登录槽 = 70 条，
//   最后的 Res_CrystalCount 之后直接跳到 install pass）。教训：上限类常量必须
//   配一条 static_assert 把「表比上限大」变成编译期错误，而不是运行期静默丢槽。
static const int kSlotsMax = 96;
static bool g_slotDead[kSlotsMax];
// （编译期断言写在 `kSlotsCount` 定义之后 —— 常量必须先声明，见本文件槽位表尾部）
static std::atomic<int> g_installedCount{0};
// 是否已跑过一次完整装钩。结构性失败的槽位（本机 ±124MB 内无跳板空洞、
// 入口是 `br xN` veneer 等）再重试一万次也还是失败，而每轮都要全量重扫
// /proc/self/maps + 重解析偏移 —— 实测由此产生了 5 次/秒、共 117 轮的空转。
static std::atomic<bool> g_installPassDone{false};

// ============================================================================
//  ⑤ 双路径挂点机器（本游戏 RVA 不可得 ⇒ 实际全部走按名路径）
// ============================================================================
static bool IsLibMapLine(const char* line, const char* lib) {
    return std::strstr(line, lib) != nullptr && std::strstr(line, ".so") != nullptr;
}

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
        LOGW(TPL_LOG " %s rva 0x%lX not in RX — try by-name", tag, (unsigned long)rva);
        return false;
    }
    if (expectInsn) {
        uint32_t got = 0;
        if (!ReadU32Guarded(tag, va, &got)) return false;
        if (got == 0 || got == 0xFFFFFFFFu || got != expectInsn) {
            LOGW(TPL_LOG " %s rva drift got=0x%08X want=0x%08X — try by-name",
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

/* ★r20（2026-10-15 底包 vc603）首次触碰延迟 + 节流 —— 治「游戏在启动流里干净退出 exit(0)」
 *
 * 现场（2026-10-17 真机四轮，`/tmp/nhsy2_r20_*.txt` 已留证）：只要我方碰过 il2cpp API，
 * 游戏就在 `Unity: Neon Abyss v…` 之后约 3.7 s **干净退出**（`Zygote: Process … exited
 * cleanly (0)`，全程 0 行 `Fatal signal` / `FATAL EXCEPTION`）；完全不碰（10.14 期 r19 的同款
 * 首启、以及本轮 rt 层解析失败时的对照轮）则正常走到 `TapTapSDK.Init done` 并持续存活。
 * 判据差异在**游戏相位**而不是绝对时间：
 *   · r19（10.14 底包，通过）：我方首次触碰 = Unity `MemoryManager` 后 +4.99 s，
 *     而 Unity 版本行 +5.12 s ⇒ 触碰只提前 0.13 s（恰在 `il2cpp_init` 完成之后）。
 *   · 本轮（10.15 底包，干净退出）：同样 +5.01 s 触碰，但版本行推迟到 +5.71 s
 *     ⇒ 提前 0.70 s，落在 `il2cpp_init` 完成**之前** ⇒ 运行时半初始化时被触碰/装钩。
 * 机制同 `Includes/Il2cppInitGate.h`（FW-20）：init 完成前从外部线程触碰 il2cpp 会让该线程
 * 进 Boehm GC「未知线程」毒态，之后必崩/被游戏带进退出。该头依赖 `il2cpp_init` 可解析，
 * 而本底包 `.dynsym` 里**没有** `il2cpp_init`（实测 23 个 il2cpp_* 名里无它）⇒ 不接线，
 * 改用「首次触碰延迟 + 最多 500 ms 一次的节流」这条不依赖符号的保守门：
 *   ① 从首次被问 API 起先静默 DELAY ms（默认 3000；环境变量 `NHSY2_FIRST_TOUCH_DELAY_MS` 可调）；
 *   ② 之后每 500 ms 才允许真正 `Load()` 一次，避免「未就绪 + 每拍重试」把 il2cpp 打爆
 *      （2026-10-17 实测未节流时 4 秒内重试 190 次）。
 * 延迟到点后若 `Load()` 仍失败，只是晚一点装钩，不会更差。 */
static long long NowMonoMs();   // 前置声明（定义在 §6.5）；本门要用

/* ★r20 诊断分级（`setprop debug.starry.il2cpp_diag <0..7>`，默认 7 = 正常）
 *   用途：定位「游戏在 `Unity: Neon Abyss v…` 之后约 3.8 s 干净退出 exit(0)」的**触发点**。
 *   逐级只增一个动作，一次重编 + 多次覆盖安装冷启即可收敛：
 *     0 = 完全不碰 il2cpp（对照）
 *     3 = 解析符号 + 台账恢复 + 自检 API 调用（不 attach、不扫类、不装钩）
 *     4 = 3 + `thread_attach` + 按图找类（FindClassInImage，只读）
 *     5 = 4 + **只装 libc 日志护盾那一个补丁**（asf.shield）
 *     6 = 5 + 登录保命钩（Login_*）
 *     7 = 6 + 功能钩（SyncHooks 全表）＝ 正常（默认）
 *   2026-10-17 首轮二分结论：0 / 3 / 4 全部**存活**（都走到 TapTapSDK.Init done / Client identity
 *   resolved），而当时 L5（全装）**退出** ⇒ 触发者是**代码补丁**，不是 il2cpp API 读写。
 *   本表继续细分是哪一类补丁。缓存于静态量（同一进程内不变；换级需 force-stop 重开）。 */
static int DiagLevel() {
    static std::atomic<int> cached{-1};
    int v = cached.load();
    if (v >= 0) return v;
    char buf[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.il2cpp_diag", buf);
    v = (n > 0) ? atoi(buf) : 7;
    if (v < 0) v = 0;
    if (v > 9) v = 9;   // 9 = L9 判决级（同值写）
    cached.store(v);
    return v;
}

static std::atomic<long long> g_firstAskMs{0};
static std::atomic<long long> g_lastLoadMs{0};

/* ★r20：登录保命钩开关（`setprop debug.starry.nhsy2_login_hooks 1` 才开；**默认关**）。
 *   2026-10-17 分级二分实测：这 3 个 Dobby 补丁会在本底包上让游戏启动约 4s 后干净退出，
 *   关掉即恢复正常启动（详见 InstallLoginAssistHooks 里的定案注释）。 */
static bool LoginHooksEnabled() {
    static std::atomic<int> cached{-1};
    int v = cached.load();
    if (v >= 0) return v == 1;
    char buf[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.nhsy2_login_hooks", buf);
    /* ★r20c 收官定案：**默认 1**（登录预算延长是必需功能；r20 曾因它会触发退出而默认关，
     *   现在退出已被 exit_group 闸就地停住，用户 2026-10-17 L3 实测（含本钩）登录与功能均正常）。 */
    v = (n > 0) ? atoi(buf) : 1;
    cached.store(v);
    return v == 1;
}

static int FirstTouchDelayMs() {
    /* ★r20（2026-10-17 定案）：默认 **0**（不延迟）。
     *   曾经默认 3000 是基于「触碰太早」的假设；分级二分已否证该假设（L3/L4 在同样时刻触碰并
     *   调用 API、甚至 attach+扫类，进程都存活；真凶只是登录链那 3 个补丁）。而延迟会让
     *   「开关下发 → SyncHooks」跑在 API 未就绪时 ⇒ `install pass: ok=0`（功能钩一个都装不上）。
     *   保留该机制仅供日后诊断：环境变量 `NHSY2_FIRST_TOUCH_DELAY_MS=<ms>`。 */
    static std::atomic<int> cached{-1};
    int v = cached.load();
    if (v >= 0) return v;
    v = 0;
    if (const char* e = getenv("NHSY2_FIRST_TOUCH_DELAY_MS")) { int t = atoi(e); if (t >= 0) v = t; }
    cached.store(v);
    return v;
}

static bool EnsureApi() {
    if (GetApi().ready) return true;
    if (DiagLevel() == 0) return false;      // 诊断 L0：完全不碰 il2cpp（对照组）
    const long long now = NowMonoMs();
    long long t0 = g_firstAskMs.load();
    if (t0 == 0) { g_firstAskMs.store(now); t0 = now; }
    if (now - t0 < static_cast<long long>(FirstTouchDelayMs())) {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) {
            LOGI(TPL_LOG " api: 首次触碰延迟 %d ms（等 il2cpp_init 完成，FW-20 同族：本底包实测在版本行前 0.70s 触碰会被游戏带进 exit(0)，r19 只提前 0.13s 才侥幸安全）",
                 FirstTouchDelayMs());
        }
        return false;                       // 门未到：本拍一次 il2cpp 调用都不做
    }
    if (now - g_lastLoadMs.load() < 500) return false;   // 节流：最多 500 ms 一次
    g_lastLoadMs.store(now);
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

// ============================================================================
//  §⑤.1 极小函数（入口 16 字节内出现 RET）专用「4 字节 B 补丁」挂钩
//
//  ★ 为什么 Dobby 不能用（2026-10-08 真机实测真根因）：
//    Dobby 的 arm64 内联补丁**固定改写入口 16 字节**，而 IL2CPP 会把 8 字节 /
//    12 字节的 getter（`ldr/mov/cset` + `ret`）**紧挨着**排布。实测原码：
//      get_CoolingTime  @0x7356f64c4c : BD42A800 D65F03C0 | BD02A800 D65F03C0
//                        = ldr s0,[x0,#0x2a8]; ret | str s0,[x0,#0x2a8]; ret
//                          └ get_CoolingTime(8B) ┘  └ set_CoolingTime(8B) ┘
//      get_AppliesToCurrentPlatform @0x7357627268 : 52800020 D65F03C0 | 2A1F03E0 D65F03C0
//                        = mov w0,#1; ret | mov w0,wzr; ret
//                          └ AppliesToCurrentPlatform(8B) ┘ └ HasContentOverride(8B) ┘
//    ⇒ 挂钩前者时 Dobby 的 16 字节补丁**整个吃掉邻居函数体**，把邻居入口变成
//      补丁的中间指令（二次探针实测读到邻居入口 = `D61F0220` = `br x17`，正是
//      Dobby 补丁的第 2 条指令）⇒ 游戏调用邻居时乱跳，栈上出现
//      `Hooked_Std_HasContentOverride` 自递归 506 层后 SIGSEGV(fault addr 0xb8)。
//
//  做法：只改写入口**第 1 条指令（4 字节）**为 `B <dest>`，邻居完全不受影响：
//    · hookFn 与 target 同在 ±128MB 内 ⇒ dest = hookFn，零额外映射
//    · 否则在 target 附近 mmap 一页写
//        [+0x00] ldr x17, #8   (0x58000051)
//        [+0x04] br  x17       (0xD61F0220)
//        [+0x08] .quad hookFn
//      再 `B <该页>`（该页由 MmapPageNear 保证落在 ±124MB 内）
//    orig 是普通函数指针，位置不受 ±128MB 限制 ⇒ 单独一页放「原样副本 + 回跳」：
//        [+0x00] target 前 16 字节原样副本（调 orig ≡ 调原函数）
//        [+0x10] B target+16
//      **要求前 16 字节内出现 RET**（极小函数恒满足）⇒ 副本必然在走到回跳前
//      就已 ret；16 字节内无 RET 则本路径根本不启用。
//
//  对其它游戏 / 其它槽位零影响：只有「入口 16 字节内有 RET」的槽位走本路径，
//  其余仍走 Dobby，回退语义完全不变。
// ============================================================================
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

struct MapRange { uintptr_t s; uintptr_t e; };

// 指针 → 有符号 64 位（便于算 B 指令的字节距离；指针不能直接 static_cast 到整型）
static inline int64_t PtrI64(const void* p) {
    return static_cast<int64_t>(reinterpret_cast<uintptr_t>(p));
}

// 读 /proc/self/maps 全量快照（按地址升序）。
//
// ★ 必须动态分配、不能定长：实测本机 6334 条映射，定长 4096 会**截断到低地址段**，
//   而目标地址（0x735a2af8d0 这类 il2cpp 方法）在高地址段 ⇒ 截断后「空闲判定」会把
//   已映射的游戏代码页误判成空洞，再 MAP_FIXED 落页就会**覆盖游戏代码**。
static MapRange* MapsSnapshot(int* outN) {
    const int kCap = 32768;
    static MapRange* buf = nullptr;
    static std::mutex mtx;
    *outN = 0;
    std::lock_guard<std::mutex> lk(mtx);
    if (!buf) buf = static_cast<MapRange*>(malloc(sizeof(MapRange) * static_cast<size_t>(kCap)));
    if (!buf) return nullptr;
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return nullptr;
    char line[512];
    int n = 0;
    while (n < kCap && fgets(line, sizeof(line), f)) {
        unsigned long long s = 0, e = 0;
        if (sscanf(line, "%llx-%llx", &s, &e) != 2) continue;
        buf[n].s = static_cast<uintptr_t>(s);
        buf[n].e = static_cast<uintptr_t>(e);
        ++n;
    }
    fclose(f);
    // /proc/self/maps 本身有序 ⇒ 插入排序在有序输入上是 O(n)，顺带兜住乱序
    for (int i = 1; i < n; ++i) {
        const MapRange k = buf[i];
        int j = i - 1;
        while (j >= 0 && buf[j].s > k.s) { buf[j + 1] = buf[j]; --j; }
        buf[j + 1] = k;
    }
    *outN = n;
    return buf;
}

// 把 4 字节写进代码页（临时放开 RWX，写完立刻收回 RX）
static int SvcMprotect(void* addr, size_t len, int prot);   // ★r20 前置声明（定义见 §⑦.6e）
/* ★r24：绕开 mprotect 的代码页写入通道（`/proc/self/mem` + FOLL_FORCE）。
 *  动机（真机实测 2026-10-25）：vc646 上「任何 mprotect(RWX)+写代码页」都会在 ~10 s 内
 *  触发 themis 的反篡改（exit_group / 崩溃风暴），而 r20 已证「同值写也触发 ⇒ 不是内容校验」。
 *  内核给 /proc/self/mem 的写走 FOLL_FORCE，**不改页表权限、不调用 mprotect** ⇒ 是一个
 *  与 r20 实验过的动作面（libc mprotect / 裸 svc mprotect / soft-dirty 清理）都不重叠的新通道。
 *  prop `debug.starry.nhsy2_patchmem`：1（默认）= 优先走它；0 = 老路径（mprotect）。 */
static bool MemWriteU32ViaProcSelf(const char* tag, void* target, uint32_t value) {
    static std::atomic<int> g_fd{-2};
    int fd = g_fd.load(std::memory_order_relaxed);
    if (fd == -2) {
        fd = open("/proc/self/mem", O_RDWR | O_CLOEXEC);
        g_fd.store(fd, std::memory_order_relaxed);
    }
    if (fd < 0) return false;
    const ssize_t n = pwrite(fd, &value, sizeof(value),
                             static_cast<off_t>(reinterpret_cast<uintptr_t>(target)));
    if (n != static_cast<ssize_t>(sizeof(value))) {
        static std::atomic<int> once{0};
        if (once.fetch_add(1) < 3)
            LOGW(TPL_LOG " %s /proc/self/mem 写入失败 n=%zd errno=%d @%p（退回 mprotect 路径）",
                 tag, n, errno, target);
        return false;
    }
    __builtin___clear_cache(reinterpret_cast<char*>(target),
                            reinterpret_cast<char*>(target) + sizeof(value));
    return true;
}

static int PatchMemMode() {
    static int cached = -1;
    if (cached >= 0) return cached;
    char b[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.nhsy2_patchmem", b);
    cached = (n > 0) ? atoi(b) : 1;
    return cached;
}

static bool CodePatchU32(const char* tag, void* target, uint32_t value) {
    if (PatchMemMode() == 1 && MemWriteU32ViaProcSelf(tag, target, value)) {
        static std::atomic<int> once{0};
        if (once.fetch_add(1) < 4)
            LOGI(TPL_LOG " %s 代码页写入走 /proc/self/mem（未调用 mprotect）@%p", tag, target);
        return true;
    }
    long ps = sysconf(_SC_PAGESIZE);
    if (ps <= 0) ps = 4096;
    const uintptr_t page = reinterpret_cast<uintptr_t>(target) & ~static_cast<uintptr_t>(ps - 1);
    if (SvcMprotect(reinterpret_cast<void*>(page), static_cast<size_t>(ps),
                    PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGW(TPL_LOG " %s mprotect RWX 失败 errno=%d @%p", tag, errno, target);
        return false;
    }
    *reinterpret_cast<volatile uint32_t*>(target) = value;
    __builtin___clear_cache(reinterpret_cast<char*>(target),
                            reinterpret_cast<char*>(target) + 4);
    SvcMprotect(reinterpret_cast<void*>(page), static_cast<size_t>(ps), PROT_READ | PROT_EXEC);
    return true;
}

struct MapCand { uintptr_t a; uintptr_t d; };   // 候选页首地址 + 与 target 的字节距离

// 在 target 附近（|addr-target| ≤ 124MB ⇒ 稳落在 arm64 `B` 的 ±128MB 内）的
// **真实未映射空洞**里落一页（RW；调用方写完自行 mprotect 成 RX）。
//
// 为什么不再「按对齐步长盲扫」：libil2cpp 的 26 个 PT_LOAD 段散布在 8GB 地址空间里，
// 段间空洞普遍只有 4KB~60KB 且**不按 64KB 对齐**。实测 target=0x735a2af8d0 的
// ±120MB 窗口内有 69 条映射、10 个 ≥4KB 空洞，最大 60KB
// （0x73531d1000-0x73531e0000，ΔT=-112.8MB）—— 按 64KB 步进扫时，窗口内唯一的
// 64KB 对齐点 0x73531e0000 恰是空洞的**结束**地址（不含）⇒ 一个都命中不了，
// 于是 40 槽里 3 个极小函数槽位全部报「找不到 ±120MB 内的跳板空洞」。
// 故改为「枚举 maps 缺口 → 按离 target 由近到远依次尝试」。
static void* MmapPageNear(void* target, size_t size) {
    const uintptr_t t = reinterpret_cast<uintptr_t>(target);
    const uintptr_t maxDist = 0x7C00000ULL;      // 124MB（B 是 ±128MB，留 4MB 余量）
    const uintptr_t lo = (t > maxDist) ? (t - maxDist) : 0x10000ULL;
    const uintptr_t hi = t + maxDist;
    const uintptr_t need = (static_cast<uintptr_t>(size) + 0xFFFULL) & ~static_cast<uintptr_t>(0xFFFULL);

    int n = 0;
    const MapRange* m = MapsSnapshot(&n);
    if (!m || n <= 0) {
        LOGW(TPL_LOG " MmapPageNear: /proc/self/maps 读取失败 @%p", target);
        return nullptr;
    }

    static MapCand cands[256];
    int cn = 0;
    uintptr_t cur = lo;
    for (int i = 0; i < n && cn < 256; ++i) {
        if (m[i].e <= cur) continue;
        if (m[i].s > cur) {                      // 空洞 [cur, m[i].s)
            const uintptr_t a = (cur + 0xFFFULL) & ~static_cast<uintptr_t>(0xFFFULL);
            if (a >= 0x10000ULL && a + need <= m[i].s && a + need <= hi) {
                cands[cn].a = a;
                cands[cn].d = (a > t) ? (a - t) : (t - a);
                ++cn;
            }
        }
        if (m[i].e > cur) cur = m[i].e;
        if (cur >= hi) break;
    }
    if (cur < hi && cn < 256) {                  // 尾部空洞 [cur, hi)
        const uintptr_t a = (cur + 0xFFFULL) & ~static_cast<uintptr_t>(0xFFFULL);
        if (a + need <= hi) {
            cands[cn].a = a;
            cands[cn].d = (a > t) ? (a - t) : (t - a);
            ++cn;
        }
    }
    if (cn <= 0) {
        LOGW(TPL_LOG " MmapPageNear: ±124MB 内无 %lu 字节空洞（maps=%d）@%p",
             static_cast<unsigned long>(need), n, target);
        return nullptr;
    }
    for (int i = 1; i < cn; ++i) {               // 按距离升序
        const MapCand k = cands[i];
        int j = i - 1;
        while (j >= 0 && cands[j].d > k.d) { cands[j + 1] = cands[j]; --j; }
        cands[j + 1] = k;
    }

    // 只用 MAP_FIXED_NOREPLACE：候选刚由 maps 快照确认空闲，但快照与本调用之间
    // 别的线程可能已占位 —— NOREPLACE 让内核替我们兜住（EEXIST ⇒ 试下一个候选），
    // 绝不覆盖既有映射。仅当内核对 NOREPLACE 返回 EINVAL（< 4.17）才退回 MAP_FIXED。
    bool sawEINVAL = false;
    for (int i = 0; i < cn; ++i) {
        errno = 0;
        void* p = mmap(reinterpret_cast<void*>(cands[i].a), need, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == reinterpret_cast<void*>(cands[i].a)) {
            LOGI(TPL_LOG " MmapPageNear: 跳板页 %p ΔT=%.1fMB（%d 个候选中第 %d 近）",
                 p, static_cast<double>(cands[i].d) / 1048576.0, cn, i + 1);
            return p;
        }
        if (p != MAP_FAILED) munmap(p, need);    // 理论上不会发生；保险收回
        else if (errno == EINVAL) sawEINVAL = true;
    }
    if (sawEINVAL) {
        errno = 0;
        void* p = mmap(reinterpret_cast<void*>(cands[0].a), need, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
        if (p == reinterpret_cast<void*>(cands[0].a)) {
            LOGI(TPL_LOG " MmapPageNear: 跳板页 %p ΔT=%.1fMB（MAP_FIXED 回退）",
                 p, static_cast<double>(cands[0].d) / 1048576.0);
            return p;
        }
    }
    LOGW(TPL_LOG " MmapPageNear: %d 个候选全部 mmap 失败 errno=%d @%p", cn, errno, target);
    return nullptr;
}

// ================= ★ r17：跳板页池（一页共享给同窗所有槽位） =================
//  背景（2026-10-12 r16 真机 04:04 装机自检）：`MmapPageNear` 每次为**一个**槽位找**一整页**
//  空洞，而本机 libil2cpp 窗口内的空洞极小（实测整窗只剩 8KB：0x754d3fe000-0x754d400000）。
//  前两个槽位各吃掉一页之后，同窗口后续槽位全部报
//    `MmapPageNear: ±124MB 内无 4096 字节空洞（maps=418X）@0x754xxxxxxx`
//  ⇒ 静默丢掉 4 个槽位：`Res_CrystalCountImpl`（无限水晶主挂点，veneer 4 字节补丁）、
//    `Res_GitterCoin`（金币通道）、`Std_IsFreeBoss`/`Std_IsFreeLevel`（解锁标准版），
//    装机行从 r15 的 `install pass: ok=69 dead=0/72` 退化成 `ok=66 dead=0/72`。
//  对策：一页只 mmap 一次，之后按 16 字节粒度切给**所有** |ΔT| ≤ 124MB 的槽位复用。
//    每个桩只占 16-20 字节 ⇒ 4KB 可服务上百个桩，窗内消耗从「每槽一页」降到「每窗一页」。
//    这修的是**确定性**：同一份代码在不同本机布局下不再随机丢槽（r15 命中、r16 不命中）。
//  权限：池页落地即 RWX（同一页会被多个槽位先后写入，不能装完一个就收成 RX）；
//    只作用在我们自己的匿名页上，不改游戏代码页的权限模型。
struct TrampPool { uintptr_t base; uint32_t size; uint32_t used; };
static TrampPool g_trampPools[16];
static int g_trampPoolCount = 0;
static std::mutex g_trampPoolMtx;

// 在 target 附近切一块可执行暂存（优先复用窗外 124MB 内已有的池页）
static void* TrampAllocNear(void* target, uint32_t size) {
    const uintptr_t t = reinterpret_cast<uintptr_t>(target);
    const uintptr_t maxDist = 0x7C00000ULL;                     // 同 MmapPageNear：124MB
    const uint32_t need = (size + 15u) & ~15u;                  // 16 字节对齐（B/字面量都够用）
    std::lock_guard<std::mutex> lk(g_trampPoolMtx);
    for (int i = 0; i < g_trampPoolCount; ++i) {
        TrampPool& p = g_trampPools[i];
        const uintptr_t d = (p.base > t) ? (p.base - t) : (t - p.base);
        if (d > maxDist || p.size - p.used < need) continue;
        void* r = reinterpret_cast<void*>(p.base + p.used);
        p.used += need;
        return r;
    }
    if (g_trampPoolCount >= static_cast<int>(sizeof(g_trampPools) / sizeof(g_trampPools[0]))) {
        LOGW(TPL_LOG " 跳板池已满（%d 页）@%p", g_trampPoolCount, target);
        return nullptr;
    }
    void* page = MmapPageNear(target, 0x1000);
    if (!page) return nullptr;                                  // 该窗确实没有空洞（无解）
    if (mprotect(page, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGW(TPL_LOG " 跳板池页 %p 置 RWX 失败 errno=%d", page, errno);
        munmap(page, 0x1000);
        return nullptr;
    }
    TrampPool& p = g_trampPools[g_trampPoolCount++];
    p.base = reinterpret_cast<uintptr_t>(page);
    p.size = 0x1000;
    p.used = need;
    const uintptr_t d = (p.base > t) ? (p.base - t) : (t - p.base);
    LOGI(TPL_LOG " 跳板池 #%d %p ΔT=%.1fMB（池内每桩 16 字节，窗内槽位共用这一页）",
         g_trampPoolCount, page, static_cast<double>(d) / 1048576.0);
    return page;
}

// 池页落地时已是 RWX；从池里切出来的地址可能不在页首 ⇒ 先对齐再 mprotect。
// 非池页（HookTiny4 里「附近无空洞」的退路 `mmap(nullptr,0x1000,RW)`）必须升到 RX 才能执行。
static bool TrampMakeExec(void* page) {
    if (!page) return false;
    const uintptr_t pg = reinterpret_cast<uintptr_t>(page) & ~static_cast<uintptr_t>(0xFFFULL);
    if (mprotect(reinterpret_cast<void*>(pg), 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGW(TPL_LOG " TrampMakeExec: mprotect RWX 失败 errno=%d @%p", errno, page);
        return false;
    }
    __builtin___clear_cache(reinterpret_cast<char*>(pg), reinterpret_cast<char*>(pg) + 0x1000);
    return true;
}

// 入口 16 字节是否「极小且可安全 4 字节挂钩」
static bool TinyHookable(const uint32_t w[4], int retAt) {
    if (retAt < 0 || retAt > 3) return false;                 // 无 RET ⇒ 走 Dobby
    // ★ 2026-10-11：原样副本只执行到 RET 为止，因此必须对**执行到的每条指令**（w[0..retAt]）
    //   检查 PC 相对形式 —— 原来只查 w[0]，像 `ldr x0,[x0,#0x10]; b.cond …; ret` 这种会把
    //   PC 相对分支原样搬进副本 ⇒ 在副本地址上跳错。只做收紧：判不安全即跳过该槽位。
    for (int i = 0; i <= retAt; ++i) {
        const uint32_t x = w[i];
        if ((x & 0xFC000000u) == 0x14000000u) return false;      // B
        if ((x & 0xFC000000u) == 0x94000000u) return false;      // BL
        if ((x & 0xFFFFFC1Fu) == 0xD61F0000u) return false;      // BR xN（veneer，静态不可解）
        if ((x & 0xFFFFFC1Fu) == 0xD63F0000u) return false;      // BLR xN
        if ((x & 0x9F000000u) == 0x90000000u) return false;      // ADRP（PC 相对，副本失效）
        if ((x & 0x9F000000u) == 0x10000000u) return false;      // ADR
        if ((x & 0xFF000010u) == 0x54000000u) return false;      // B.cond（PC 相对）
        if ((x & 0x7E000000u) == 0x34000000u) return false;      // CBZ / CBNZ
        if ((x & 0x7E000000u) == 0x36000000u) return false;      // TBZ / TBNZ
        if ((x & 0x3B000000u) == 0x18000000u) return false;      // LDR (literal)：PC 相对取常量
    }
    return true;
}

static bool HookTiny4(const char* tag, const char* label, void* target, void* hook, void** orig) {
    // ---- A) orig 跳板：原样副本 + 回跳（orig 是普通函数指针，位置不受 ±128MB 限制）----
    void* pageA = TrampAllocNear(target, 32);   // 5 word（4 条原样副本 + 回跳）⇒ 32 字节足够
    const bool aNear = (pageA != nullptr);
    if (!pageA) {   // 该窗真的没有空洞（极罕见）：退回任意页，副本尾部改用 ret 收尾
        pageA = mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    }
    if (pageA == MAP_FAILED) {
        LOGW(TPL_LOG " %s %s orig 跳板页 mmap 失败", tag, label);
        return false;
    }
    uint32_t* a = reinterpret_cast<uint32_t*>(pageA);
    for (int i = 0; i < 4; ++i) {
        if (!ReadU32Guarded(tag, reinterpret_cast<const uint32_t*>(target) + i, &a[i])) {
            return false;                       // ★ 池页不许 munmap（同页还有别的槽位的桩）
        }
    }
    if (aNear) {
        // 副本执行完（retAt ≤ 3 ⇒ 必在 16 字节内 ret）后本应回到 target+16
        const int64_t d = (PtrI64(reinterpret_cast<char*>(target) + 16) -
                           PtrI64(reinterpret_cast<char*>(pageA) + 16)) / 4;
        a[4] = 0x14000000u | (static_cast<uint32_t>(d) & 0x03FFFFFFu);
    } else {
        a[4] = 0xD65F03C0u;   // ret（安全终止；正常路径永不可达，因为副本里含 RET）
    }
    if (!TrampMakeExec(pageA)) {                 // 池页已 RWX；退路页 RW→RWX
        return false;
    }

    // ---- B) 入口 4 字节 B 补丁 ----
    void* dest = hook;
    const int64_t dHook = (PtrI64(hook) - PtrI64(target)) / 4;
    if (dHook > 0x1FFFFFFLL || dHook < -0x2000000LL) {
        void* pageN = TrampAllocNear(target, 32);   // ldr x17,#8 + br x17 + 8B 字面量 = 16B
        if (!pageN) {
            LOGW(TPL_LOG " %s %s 找不到 ±124MB 内的跳板空洞 — 放弃该槽位", tag, label);
            return false;
        }
        uint32_t* n = reinterpret_cast<uint32_t*>(pageN);
        n[0] = 0x58000051u;   // ldr x17, #8
        n[1] = 0xD61F0220u;   // br  x17
        *reinterpret_cast<uint64_t*>(n + 2) = reinterpret_cast<uint64_t>(hook);
        if (!TrampMakeExec(pageN)) {
            return false;
        }
        dest = pageN;
        LOGI(TPL_LOG " %s %s hook 距目标 %.1fMB > 128MB ⇒ 邻近跳板 %p（原样副本 %p）",
             tag, label, static_cast<double>(dHook) * 4.0 / 1048576.0, pageN, pageA);
    }
    const int64_t dB = (PtrI64(dest) - PtrI64(target)) / 4;
    if (dB > 0x1FFFFFFLL || dB < -0x2000000LL) {
        LOGW(TPL_LOG " %s %s B 补丁超出 ±128MB — 放弃该槽位", tag, label);
        return false;
    }
    if (!CodePatchU32(tag, target,
                      0x14000000u | (static_cast<uint32_t>(dB) & 0x03FFFFFFu))) {
        return false;
    }
    if (orig) *orig = pageA;
    return true;
}

// ================= ★ r12b：只改入口 4 字节的挂钩（不碰 16 字节窗口） =================
//  背景（2026-10-12 真机，用户 m05208「进游戏直接闪退了」）：`SpriteManager` 那条
//  `mov w1,#imm ; b <共享实现>` 的 veneer 目标，其 16 字节窗口内**另有**一个方法入口
//  （真机取证：`GetCustomSpriteTypeCount`）⇒ 只要用 Dobby（固定改写入口 16 字节）就会把
//  邻居的方法入口改成野指令，一进关对方代码首次运行即 SIGSEGV（r7 事故同机理）。
//  做法：**完全不碰目标函数**，只把 veneer 入口的第一条指令（MOVZ/MOVN）换成 `b <hook>`；
//  4 字节补丁只覆盖 veneer 自己的 +0..+3（veneer 只有 8 字节，+8 起的邻居入口不动）。
//  钩子内部直接调用**真实现**（不需要任何 orig 跳板，因为我们不修改目标函数）。
static bool PatchEntryBranch4(const char* tag, const char* label, void* entry, void* hook) {
    if (!DiagAllowPatch(tag)) {   // ★r20 诊断：4 字节入口补丁同受补丁闸约束
        LOGW(TPL_LOG " diag L%d：跳过入口补丁 %s %s", DiagLevel(), tag, label);
        return false;
    }
    if (!entry || !hook) return false;
    if (!Il2Cpp::IsExecutableRange(reinterpret_cast<uintptr_t>(entry), 4) &&
        !Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(entry), 4)) {
        LOGW(TPL_LOG " %s %s 入口 %p 不可执行且不可读 — 放弃该挂点", tag, label, entry);
        return false;
    }
    void* dest = hook;
    void* pageN = nullptr;
    const int64_t dHook = (PtrI64(hook) - PtrI64(entry)) / 4;
    if (dHook > 0x1FFFFFFLL || dHook < -0x2000000LL) {
        pageN = TrampAllocNear(entry, 32);   // ldr x17,#8 + br x17 + 8B 字面量 = 16B
        if (!pageN) {
            LOGW(TPL_LOG " %s %s 找不到 ±124MB 内的跳板空洞 — 放弃该挂点", tag, label);
            return false;
        }
        uint32_t* n = reinterpret_cast<uint32_t*>(pageN);
        n[0] = 0x58000051u;   // ldr x17, #8
        n[1] = 0xD61F0220u;   // br  x17
        *reinterpret_cast<uint64_t*>(n + 2) = reinterpret_cast<uint64_t>(hook);
        if (!TrampMakeExec(pageN)) {
            return false;
        }
        dest = pageN;
        LOGI(TPL_LOG " %s %s hook 距入口 %.1fMB > 128MB ⇒ 邻近跳板 %p",
             tag, label, static_cast<double>(dHook) * 4.0 / 1048576.0, pageN);
    }
    const int64_t dB = (PtrI64(dest) - PtrI64(entry)) / 4;
    if (dB > 0x1FFFFFFLL || dB < -0x2000000LL) {
        LOGW(TPL_LOG " %s %s 4 字节 B 补丁超出 ±128MB — 放弃该挂点", tag, label);
        return false;
    }
    if (!CodePatchU32(tag, entry, 0x14000000u | (static_cast<uint32_t>(dB) & 0x03FFFFFFu))) {
        return false;
    }
    return true;
}

// ================= ★ r12b：16 字节窗口内的「外来方法入口」检测 =================
//  Dobby 的入口补丁固定改写 16 字节 ⇒ 只要窗口 [target,target+16) 里存在**别的方法入口**，
//  那个方法一被调用就跳到野指令（r7/r12 两次真机 SIGSEGV 的同一根因）。
//  判据来源：r12 真机日志 `该实现 16 字节窗口内另有 1 个方法入口：GetCustomSpriteTypeCount`。
//  返回窗口内外来入口个数（≤4 条名字写进 namesOut，可为空）。
static int ForeignEntryInWindow(void* klass, void* target, const char** namesOut, int namesCap) {
    if (!klass || !target || !GetApi().class_methods) return 0;
    void* iter = nullptr;
    int guard = 0, n = 0;
    char* end = reinterpret_cast<char*>(target) + 16;
    while (true) {
        void* mi = GetApi().class_methods(klass, &iter);
        if (!mi) break;
        if (++guard > 4096) break;
        void* f = *reinterpret_cast<void**>(mi);
        if (!OkPtr(f) || f == target) continue;
        if (f >= target && f < end) {
            if (namesOut && n < namesCap) {
                namesOut[n] = GetApi().method_get_name ? GetApi().method_get_name(mi) : nullptr;
            }
            ++n;
        }
    }
    return n;
}

// ★ 2026-10-11：已成功挂钩的入口表。同一入口被两个槽位命中时，第二次必须跳过——
//   再挂一次会把我们自己的补丁字节当成「原序言」重定位，等于自毁；转发器解析后
//   也要用同一张表判冗余（例：Attri.get_Item 转发到 Attri.Get，后者已被前面的槽位挂钩）。
static void* g_hookEntries[128];
static int   g_hookEntryN = 0;

// ★ 2026-10-11：因「入口形态不安全」被主动跳过的槽位数（与「方法找不到」的 dead 区分开，
//   装机汇总会单独打一行；跳过的原因逐条打在 WARN/INFO 里）
static std::atomic<int> g_installSkip{0};

static bool HookEntryAlready(void* p) {
    for (int i = 0; i < g_hookEntryN; ++i) if (g_hookEntries[i] == p) return true;
    return false;
}
static void HookEntryNote(void* p) {
    if (g_hookEntryN < 128) g_hookEntries[g_hookEntryN++] = p;
}

// 解开「入口即无条件 B」的转发器链，返回真实实现；>4 跳或越界返回 nullptr
static void* ResolveBranchForwarders(const char* tag, void* fn, int* hopsOut) {
    void* cur = fn;
    int   hops = 0;
    while (hops < 4) {
        uint32_t w0 = 0;
        if (!ReadU32Guarded(tag, reinterpret_cast<const uint32_t*>(cur), &w0)) break;
        if ((w0 & 0xFC000000u) != 0x14000000u) break;            // 不是无条件 B ⇒ 已达真实实现
        int64_t imm = static_cast<int64_t>(w0 & 0x03FFFFFFu);
        if (imm & 0x02000000LL) imm -= 0x04000000LL;             // B: 26 位立即数符号扩展
        void* dest = reinterpret_cast<char*>(cur) + (imm << 2);
        if (!OkPtr(dest)) { cur = nullptr; break; }
        cur = dest;
        ++hops;
    }
    if (hopsOut) *hopsOut = hops;
    return cur;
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

    // ---- 探针（★ 2026-10-08）：记录 methodPointer 与函数体前 16 字节 ----
    //  用途：① 判「两个不同方法是否共用同一个 methodPointer」；
    //        ② 判「函数体是否短到 Dobby 无法安全重定位」（16 字节内出现 RET / 分支）
    //           —— 见 §⑤.1：Dobby 固定改写入口 16 字节，会吃掉紧邻的邻居方法。
    uint32_t w[4] = {0, 0, 0, 0};
    {
        const uint32_t* code = reinterpret_cast<const uint32_t*>(fn);
        for (int i = 0; i < 4; ++i) ReadU32Guarded(tag, code + i, &w[i]);
    }
    int retAt = -1;
    for (int i = 0; i < 4; ++i) {
        if ((w[i] & 0xFFFFFC1Fu) == 0xD65F0000u) { retAt = i; break; }  // RET
    }
    bool tiny = TinyHookable(w, retAt);
    LOGI(TPL_LOG " %s probe %s.%s ptr=%p code=%08X %08X %08X %08X%s",
         tag, cls, method, fn, w[0], w[1], w[2], w[3],
         tiny ? "  <-TINY/RET -> 4B 补丁" : ((retAt >= 0) ? "  <-RET" : ""));

    // ---- ★ 真机根因闸门 A（2026-10-11）：入口是「转发器」。----
    //   IL2CPP 会把只有一条 `b <真实实现>` 的 4 字节方法紧挨着排布，且真实实现常就在同一
    //   16 字节窗口内。本游戏实例：Attri.get_Item @0x3cf9d78 = `b Attri.Get`，+0x4 =
    //   `mov w2,#1; b <共享实现>`（8 字节方法），+0x8 = `b <共享实现>`（4 字节方法），
    //   +0xc = 共享实现本体。Dobby 的 16 字节补丁会把这 4 个入口一起改写：
    //   +0x4 变成补丁中段的 `br x17`（野跳 ⇒ 落进别的 hook 自递归 ⇒ SIGSEGV fault addr 0xb8，
    //   与 2026-10-08 记录的事故 fault 偏移一致），+0x8/+0xc 变成钩子地址的高低半字
    //   （未定义指令 ⇒ SIGILL）。做法：顺链解析到真实实现再挂钩；已被前面槽位挂钩则判冗余跳过。
    {
        int hops = 0;
        void* real = ResolveBranchForwarders(tag, fn, &hops);
        if (!real) {
            LOGW(TPL_LOG " %s %s.%s 入口转发链 %d 跳后越界 — 跳过该槽位",
                 tag, cls, method, hops);
            g_installSkip.fetch_add(1);
            return false;
        }
        if (real != fn) {
            if (HookEntryAlready(real)) {
                LOGI(TPL_LOG " %s %s.%s 入口为转发器（%d 跳）→ 真实实现 %p 已被前面槽位挂钩"
                             " — 跳过冗余槽位（功能已覆盖；用 16 字节补丁会吃掉邻居入口）",
                     tag, cls, method, hops, real);
                g_installSkip.fetch_add(1);
                return false;
            }
            LOGI(TPL_LOG " %s %s.%s 入口为转发器（%d 跳，原入口 %p）→ 改挂真实实现 %p"
                         "（避免 Dobby 16 字节补丁改写紧随其后的邻居方法入口）",
                 tag, cls, method, hops, fn, real);
            fn = real;
            for (int i = 0; i < 4; ++i) {
                ReadU32Guarded(tag, reinterpret_cast<const uint32_t*>(fn) + i, &w[i]);
            }
            retAt = -1;
            for (int i = 0; i < 4; ++i) {
                if ((w[i] & 0xFFFFFC1Fu) == 0xD65F0000u) { retAt = i; break; }
            }
            tiny = TinyHookable(w, retAt);
        }
        if (HookEntryAlready(fn)) {
            LOGW(TPL_LOG " %s %s.%s 入口 %p 已被前面的槽位挂钩 — 跳过重复槽位"
                         "（避免二次补丁把补丁字节当原序言重定位）", tag, cls, method, fn);
            g_installSkip.fetch_add(1);
            return false;
        }
    }

    // ---- ① 入口是 `br xN` veneer：静态不可解开，Dobby 同样无法安全挂钩 ⇒ 跳过 ----
    if ((w[0] & 0xFFFFFC1Fu) == 0xD61F0000u) {
        LOGW(TPL_LOG " %s %s.%s 入口为 `br xN` veneer（需寄存器上下文，不可静态解开）"
                     " — 跳过该槽位", tag, cls, method);
        g_installSkip.fetch_add(1);
        return false;
    }

    // ---- ② 极小函数（16 字节内出现 RET）：只补 4 字节，绝不碰邻居 ----
    if (tiny) {
        if (!HookTiny4(tag, method, fn, hook, orig)) return false;
        HookEntryNote(fn);
        LOGI(TPL_LOG " %s hooked tiny4 %s.%s(argc=%d) orig=%p",
             tag, cls, method, argc, orig ? *orig : nullptr);
        return true;
    }

    // ---- ★ 真机根因闸门 B（2026-10-11）：短函数（16 字节窗口的 +0/+4/+8 即终止指令）----
    //   函数体不足 16 字节 ⇒ Dobby 的 16 字节补丁必然改写紧随其后的邻居方法入口；
    //   而既有 4 字节路径只对「以 RET 结束」的极小函数安全（原样副本靠 RET 提前返回，
    //   且 PC 相对指令已被 TinyHookable 拒绝），对以 B/BR/BLR 结束的短函数无法重定位。
    //   ⇒ 一律跳过该槽位（fail-soft：只丢这一个槽，其它槽位照常装）。
    {
        int termAt = -1; uint32_t termW = 0;
        for (int i = 0; i <= 2; ++i) {          // +0xc 收尾 ⇒ 恰好 16 字节，Dobby 安全
            const uint32_t x = w[i];
            if ((x & 0xFFFFFC1Fu) == 0xD65F0000u || (x & 0xFC000000u) == 0x14000000u ||
                (x & 0xFFFFFC1Fu) == 0xD61F0000u || (x & 0xFFFFFC1Fu) == 0xD63F0000u) {
                termAt = i; termW = x; break;
            }
        }
        if (termAt >= 0) {
            const char* kind = ((termW & 0xFC000000u) == 0x14000000u) ? "b"
                             : ((termW & 0xFFFFFC1Fu) == 0xD61F0000u) ? "br"
                             : ((termW & 0xFFFFFC1Fu) == 0xD63F0000u) ? "blr" : "ret";
            LOGW(TPL_LOG " %s %s.%s 入口 +%d 处即 `%s`（函数体不足 16 字节）— 跳过该槽位："
                         "Dobby 16 字节补丁会改写紧随其后的邻居方法入口"
                         "（历史事故 SIGSEGV fault addr 0xb8）",
                 tag, cls, method, termAt * 4, kind);
            g_installSkip.fetch_add(1);
            return false;
        }
    }

    // ---- ③ 常规函数（入口 16 字节内无 RET/分支）：Dobby 的 16 字节补丁完全落在函数体内 ----
    //  ★ r12b（2026-10-12）：但「函数体够长」不代表窗口干净——真机取证证明 IL2CPP 会把**另一个
    //  方法的入口**放在某方法体的前 16 字节内（`SpriteManager` 那条 veneer 目标窗口里就有
    //  `GetCustomSpriteTypeCount`）。那种情况下 Dobby 一样会吃掉邻居入口 ⇒ SIGSEGV（r7/r12 同源）。
    //  所以这里再加一道：窗口内出现外来方法入口就禁用 Dobby，跳过该槽位（fail-soft，只丢这一个槽）。
    {
        const int foreign = ForeignEntryInWindow(k, fn, nullptr, 0);
        if (foreign > 0) {
            LOGW(TPL_LOG " %s %s.%s 入口 16 字节窗口内有 %d 个**外来方法入口** — 跳过该槽位："
                         "Dobby 16 字节补丁会改写邻居方法入口（r7/r12 事故同源，SIGSEGV）",
                 tag, cls, method, foreign);
            g_installSkip.fetch_add(1);
            return false;
        }
    }
    if (!DobbyHookGuarded(tag, fn, hook, orig)) return false;
    HookEntryNote(fn);
    //  ★ r16：补印**目标入口**的库名+偏移（`trampoline` 是 Dobby 的跳板，不是目标入口，
    //  离线对崩溃帧时用不上）。有了这一行，任何 tombstone / 护栏日志里的 `libil2cpp+0x…`
    //  都能立刻对上「是哪个被挂钩的方法在哪一跳崩的」。
    char offbuf[128];
    ModOff(reinterpret_cast<uintptr_t>(fn), offbuf, sizeof(offbuf));
    LOGI(TPL_LOG " %s hooked by-name %s.%s(argc=%d) trampoline=%p target=%s",
         tag, cls, method, argc, orig ? *orig : nullptr, offbuf);
    return true;
}

struct HookSlot {
    const char* tag;
    uintptr_t   rva;          // 0 = 只走按名（本游戏恒为 0）
    uint32_t    expectInsn;   // 0 = 不校验序言
    const char* ns;
    const char* cls;
    const char* method;
    int         argc;
    void*       hookFn;
    void**      origPtr;
};

static bool HookSlotInstall(const HookSlot& s) {
    if (s.origPtr && *s.origPtr) return true;
    if (s.rva && HookAtRva(s.tag, s.rva, s.expectInsn, s.hookFn, s.origPtr)) return true;
    return HookByName(s.tag, s.ns, s.cls, s.method, s.argc, s.hookFn, s.origPtr);
}

// ============================================================================
// ---- 6.1 无敌：NEON.Game.Hearts.DeductHP(DamageInfo, Int32) -> Boolean ----
//  行为型（改判定）⇒ Dobby hook。
//  实现：置 isInvincible / UnKillable 为真（让游戏自身无敌逻辑也生效，防后续
//        代码路径绕过 DeductHP），再直接返回 false（本帧不扣血）。
//  为什么不是恒真谓词：DeductHP 是「执行扣血的行为方法」，返回 false = 不扣血，
//  与 §28 禁止的「输入门禁恒真」（会表现为自动连发）不是一回事。
//
//  ★★ 2026-10-29 r30 修 bug「无敌关掉后角色仍一直无敌」（用户真机反馈）★★
//  根因（代码级确定）：本钩子只在**开无敌**时把 `isInvincible`(=+0x138) /
//    `UnKillable`(=+0x148) 写成 1，**全仓没有任何一处把它们写回**；
//    `nhsy2_OnFeatureChanged`/`nhsy2_ForceClear` 只 `g_inv.store(false)`（钩子体内
//    的开关），而钩子装上是**不卸载**的（SyncHooks 只装不删）。于是关掉开关后
//    钩子只做转发，可那两个字段仍是 1 ⇒ **游戏自己的无敌判定**继续拦住扣血，
//    表现为「关了也没用，直到换角色/重开一局」。
//  修法：把「被我们改过的 Hearts 实例 + 改之前的原值」记进一张小表；
//    关开关 / ForceClear / tick 兜底时写回原值，写前用**对象头 klass** 校验实例
//    仍活着（防对已释放内存写）。回滚成功/失败均有日志，便于 L2 判据。
static const int kInvLatchMax = 4;      // 正常只有一个玩家 Hearts，留余量

struct InvLatch {
    uintptr_t inst;       // Hearts 实例
    uint8_t   origInv;    // 我们第一次写之前 isInvincible 的值
    uint8_t   origUnk;    // 我们第一次写之前 UnKillable 的值
};

static InvLatch           g_invLatch[kInvLatchMax];
static std::atomic<int>   g_invLatchCount{0};
static std::atomic<uint32_t> g_hitInvPass{0};   // 关掉开关后「放行到原函数」的次数（判据）

// 裸字节读（对象内字段；调用点都在「已确认 OkPtr」之后）
static uint8_t ReadU8Field(void* obj, size_t off, uint8_t defv) {
    if (!OkPtr(obj) || !off) return defv;
    return *reinterpret_cast<volatile uint8_t*>(reinterpret_cast<uintptr_t>(obj) + off);
}

// 记录「这个实例被我们写过 1」，原值只认第一次（同实例重复写不覆盖原值）
static void InvLatchRemember(void* thiz) {
    const size_t offInv = g_offHeartsInv.load();
    const size_t offUnk = g_offHeartsUnkill.load();
    if (!OkPtr(thiz) || !offInv || !offUnk) return;
    const uintptr_t p = reinterpret_cast<uintptr_t>(thiz);
    const int n = g_invLatchCount.load(std::memory_order_relaxed);
    for (int i = 0; i < n && i < kInvLatchMax; ++i)
        if (g_invLatch[i].inst == p) return;
    if (n >= kInvLatchMax) return;
    g_invLatch[n].inst    = p;
    g_invLatch[n].origInv = ReadU8Field(thiz, offInv, 0);
    g_invLatch[n].origUnk = ReadU8Field(thiz, offUnk, 0);
    g_invLatchCount.store(n + 1, std::memory_order_release);
}

// 回滚：把 isInvincible / UnKillable 写回「我们动手之前」的值。
//   写前校验对象头 klass == NEON.Game.Hearts（实例被释放后内存会被复用 ⇒ 绝不能盲写）。
//   调用点：开关关掉 / ForceClear / Tick 兜底（每 200 ms 一次，见 nhsy2_Tick）。
static void InvLatchRelease(const char* why) {
    const int n = g_invLatchCount.load(std::memory_order_acquire);
    if (n <= 0) return;
    const size_t offInv = g_offHeartsInv.load();
    const size_t offUnk = g_offHeartsUnkill.load();
    if (!offInv || !offUnk) { g_invLatchCount.store(0, std::memory_order_release); return; }
    int released = 0;
    for (int i = 0; i < n && i < kInvLatchMax; ++i) {
        InvLatch& e = g_invLatch[i];
        if (!e.inst) continue;
        void* obj = reinterpret_cast<void*>(e.inst);
        bool live = OkPtr(obj);
        if (live && g_clsHearts) {
            uintptr_t klass = 0;
            if (!SafeReadU64Raw(e.inst, &klass) || reinterpret_cast<void*>(klass) != g_clsHearts)
                live = false;                       // 内存已被复用 ⇒ 不是那个玩家 Hearts
        }
        if (!live) {
            LOGW(TPL_LOG " inv: 残留回滚跳过（%s）实例已失效 inst=0x%lx", why, (unsigned long)e.inst);
            e.inst = 0;
            continue;
        }
        const uint8_t curInv = ReadU8Field(obj, offInv, 0);
        const uint8_t curUnk = ReadU8Field(obj, offUnk, 0);
        SafeWriteU8(obj, offInv, e.origInv);
        SafeWriteU8(obj, offUnk, e.origUnk);
        LOGI(TPL_LOG " inv: 无敌残留回滚（%s）inst=%p inv %u->%u unk %u->%u",
             why, obj, (unsigned)curInv, (unsigned)e.origInv, (unsigned)curUnk, (unsigned)e.origUnk);
        e.inst = 0;
        ++released;
    }
    g_invLatchCount.store(0, std::memory_order_release);
    LOGI(TPL_LOG " inv: 残留回滚完成（%s）回滚实例=%d", why, released);
}

static bool Hooked_Hearts_DeductHP(void* thiz, void* damage, int32_t count, void* method) {
    if (g_inv.load()) {
        if (OkPtr(thiz)) {
            InvLatchRemember(thiz);
            SafeWriteU8(thiz, g_offHeartsInv.load(), 1);
            SafeWriteU8(thiz, g_offHeartsUnkill.load(), 1);
        }
        const uint32_t n = g_hitInv.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 8) LOGI(TPL_LOG " inv: 挡下受伤 #%u inst=%p", n, thiz);
        return false;   // 不扣血
    }
    if (!g_origHeartsDeduct) return false;
    //  ★ r16：原函数自己崩 ⇒ 就地拦下（不闪退），落 PC/LR 定位行；本次按「未扣血」返回。
    bool ok = false, r = false;
    FS_GUARDED("orig.Hearts.DeductHP", ok,
               { r = g_origHeartsDeduct(thiz, damage, count, method); });
    //  ★ r30 判据：关掉无敌后这条「放行」必须出现（前 8 次留痕），否则说明仍被别的路径拦住
    const uint32_t np = g_hitInvPass.fetch_add(1, std::memory_order_relaxed) + 1;
    if (np <= 8) LOGI(TPL_LOG " inv: 无敌已关，DeductHP 放行 #%u inst=%p orig_ok=%d r=%d",
                      np, thiz, (int)ok, (int)r);
    return ok ? r : false;
}

//  ⑥.8 武器满级 —— 压缩「升级所需经验」，不动「分解给多少经验」（2026-10-27 r29d 定稿）
// ============================================================================
//  需求原话：「武器等级满级（…通过分解其他武器获得经验，然后提升武器的等级，最高级好像是9级，
//            等级提升对应的那些属性也需要提升，不是单纯等级的ui改变）」
//  真机反馈（r29c）：「分解后的经验会在游戏屏幕中显示导致整个游戏边卡，然后多了直接卡死，
//                    看看可以不可以不改分解后的经验，改获得经验后的加成变多？」
//
//  离线取证（内存态 global-metadata + LibCpp2IL；见 10_docs/霓虹深渊2/武器满级_抓点_20261027.md）：
//    等级/经验配置 = `NEON.Game.LootSystem.SoulLevelConfig`
//        M GetDecomposeExp(Int32 weaponLevel) -> Int32        （分解一把给多少经验）
//        M GetLevelUpRequireExp(Int32 weaponLevel[, …]) -> Int32   ← **本功能改写点**
//        M GetMaxLevel() -> Int32  / IsMaxLevel(Int32) -> Boolean
//        F _maxLevel / _levelIncrease / _expGainMultiplier / _expRequireMultiplier
//    规则结构体 `UpgradeRules`（**值类型**）：MaxLevel / LevelIncrease / ExpGainMultiplier / ExpRequireMultiplier
//    武器侧 `FirearmsPowerUp`：OnWeaponSoulDataChanged(weapon,Int32 newLevel,Int32 needExp,Int32 exp,…) 等
//    ★ 真机实测：`SoulLevelConfig.GetMaxLevel() = 9` ⇒ 满级确实是 9。
//
//  ★ 三轮事故与定案
//    r29a：强改 `LevelUpWeaponCore` 入参（第 2 参不是目标等级，+9 叠加出 10/19）+ 把值类型
//          `UpgradeRules` 的装箱对象当指针传入 ⇒ 规则表读垃圾 ⇒ 分解即卡死。**该挂点已永久删除**。
//    r29b：放大 `GetDecomposeExp` 到 200000 ⇒ 大数字上屏 + 连跳 ⇒ 主线程被拖死。
//    r29d（本版，按用户指定方向）：**分解经验保持原样**（如 20），改「经验更值钱」：
//          ① `GetLevelUpRequireExp(level)`：未满级 → 恒返回 1（每级只要 1 点经验）；
//             满级(≥9) → 返回 int32 上限 ⇒ 任何 `while (exp >= req)` 形式的循环必然终止（防空转）。
//          ② `UpgradeRules.get_ExpRequireMultiplier()`：float 标量，压到 ≤0.05 兜底（走规则对象的路径）。
//          ③ 其余 3 个挂点纯只读探针（满级值 / 升级回调 newLevel / 武器初始化时机）。
//        ⇒ 升级动作仍是**游戏自己的**（属性按它自己的规则算），我们只改了"多少经验升一级"这一个数。
static std::atomic<uint32_t> g_hitWlvMaxLv{0};    // 满级探针
static std::atomic<uint32_t> g_hitWlvChanged{0};  // 升级回调探针



// 本作真实满级：真机 `SoulLevelConfig.GetMaxLevel() = 9`（r29c 探针实测，2026-10-27）

// ---- ③ 满级值探针（只读）----
static int32_t Hooked_WlvMaxLevel(void* thiz, void* method) {
    const int32_t r = GuardedOr<int32_t>("orig.Wlv.GetMaxLevel", 0, [&]{
        return g_origWlvMaxLevel ? g_origWlvMaxLevel(thiz, method) : 0;
    });
    const uint32_t n = g_hitWlvMaxLv.fetch_add(1, std::memory_order_relaxed) + 1;
    if (r > 0) g_wlvMaxLevel.store(r, std::memory_order_relaxed);
    if (n <= 5) LOGI(TPL_LOG " wlv: SoulLevelConfig.GetMaxLevel() = %d（探针#%u）", r, n);
    return r;
}

// ---- ④ 升级后回调（只读探针：newLevel 就是 L2 判据）----
// ★r31 前置声明：「武器升级」按钮的实例记录（定义在 §6.8 末尾）
static void WlvRememberWeapon(void* inst);
static void Hooked_WlvChanged(void* thiz, void* weapon, int32_t newLevel, int32_t needExp,
                              int32_t exp, void* showTip, void* method) {
    const uint32_t n = g_hitWlvChanged.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 24)
        LOGI(TPL_LOG " wlv: OnWeaponSoulDataChanged level=%d needExp=%d exp=%d on=%d 命中#%u",
             newLevel, needExp, exp, g_wlv.load(std::memory_order_relaxed) ? 1 : 0, n);
    WlvRememberWeapon(weapon);        // ★r31：这里拿到的 weapon 就是刚升级的那把（最可靠的"当前武器"）
    if (OkPtr(weapon)) {              // ★r31d：缓存等级/所需经验/已积累经验（按钮据此算"还差多少经验"）
        g_wlvLevel.store(newLevel, std::memory_order_relaxed);
        g_wlvNeedExp.store(needExp, std::memory_order_relaxed);
        g_wlvExp.store(exp, std::memory_order_relaxed);
    }
    GuardedVoid("orig.Wlv.Changed", [&]{
        if (g_origWlvChanged) g_origWlvChanged(thiz, weapon, newLevel, needExp, exp, showTip, method);
    });
}

// ---- ④.5 ★r31「当前武器」捕获（只读）：HUD 是唯一"随时能拿到手上那把武器"的地方 ----
//  依据（2026-10-29 探针 v3 真机枚举）：
//    NEON.UI.UiWeaponLevel.GetCurrentHudWeapon() -> class          // 当前 HUD 武器
//    NEON.UI.UiWeaponLevel.RefreshWeaponSoulExp(class)             // 入参就是那把武器
//  两者都在主线程 ⇒ 既能拿实例，又能当「按钮执行泵」（Unity 对象只能在主线程碰）。

static void* Hooked_UiGetHudWeapon(void* thiz, void* method) {
    void* r = GuardedOr<void*>("orig.Ui.GetCurrentHudWeapon", nullptr,
                               [&]{ return g_origUiGetHudWeapon ? g_origUiGetHudWeapon(thiz, method) : nullptr; });
    static std::atomic<uint32_t> nc{0};
    const uint32_t n = nc.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 4) LOGI(TPL_LOG " wlv: HUD.GetCurrentHudWeapon 命中#%u -> %p", n, r);
    WlvRememberWeapon(r);
    return r;
}


static void Hooked_UiRefreshSoulExp(void* thiz, void* weapon, void* method) {
    static std::atomic<uint32_t> nc{0};
    const uint32_t n = nc.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 4) LOGI(TPL_LOG " wlv: HUD.RefreshWeaponSoulExp 命中#%u weapon=%p", n, weapon);
    WlvRememberWeapon(weapon);
    if (g_wlvClickPending.load(std::memory_order_relaxed)) WlvTryExecuteClick();   // 主线程泵
    if (!g_origUiRefreshSoulExp) return;
    GuardedVoid("orig.Ui.RefreshWeaponSoulExp", [&]{ g_origUiRefreshSoulExp(thiz, weapon, method); });
}


static bool UiIsAlive(void* inst) {
    if (!OkPtr(inst) || !g_clsUiWeaponLevel) return false;
    uintptr_t k = 0;
    if (!SafeReadU64Raw(reinterpret_cast<uintptr_t>(inst), &k)) return false;
    return reinterpret_cast<void*>(k) == g_clsUiWeaponLevel;
}

static void UiRememberHud(void* thiz) {
    if (!UiIsAlive(thiz)) return;
    const uintptr_t prev = g_uiWeaponLevelInst.exchange(reinterpret_cast<uintptr_t>(thiz), std::memory_order_relaxed);
    if (prev != reinterpret_cast<uintptr_t>(thiz))
        LOGI(TPL_LOG " wlv: 记下 HUD 实例=%p（武器升级按钮取「当前武器」用）", thiz);
}

static void Hooked_UiOnEnable(void* thiz, void* method) {
    UiRememberHud(thiz);
    if (g_origUiOnEnable) GuardedVoid("orig.Ui.OnEnable", [&]{ g_origUiOnEnable(thiz, method); });
}

static void Hooked_UiStart(void* thiz, void* method) {
    UiRememberHud(thiz);
    if (g_origUiStart) GuardedVoid("orig.Ui.Start", [&]{ g_origUiStart(thiz, method); });
}

// ---- ⑤ 武器初始化（只读探针；不在此处升级）----// ★r31 前置声明（「武器升级」按钮的实例记录/主线程执行泵，定义见本节末尾）
static void WlvRememberWeapon(void* inst);

static void Hooked_WlvEnsure(void* thiz, void* method) {
    WlvRememberWeapon(thiz);
    GuardedVoid("orig.Wlv.EnsureSoulData", [&]{ if (g_origWlvEnsure) g_origWlvEnsure(thiz, method); });
}

// ============ ★r31 一次性取证（只读探针）：武器升级链路的真实入参 ============
//  目的：把「点一次升一级」做成按钮前，先拿到游戏自己的两个事实：
//    ① 当前武器实例 + 当前等级（HUD 每帧调 GetRequiredExpForNextLevel(actor, level) ⇒ 天然可得）
//    ② 真正触发升级的 LevelUpWeapon(int,int) 两个入参到底是什么意思
//  两者都只记录 + 原样转发，不改任何游戏状态。
static std::atomic<uintptr_t> g_wlvWeapon{0};      // 最近一次 HUD 查询的武器实例
static std::atomic<int32_t>   g_wlvCurLevel{0};    // 该武器当时的等级（HUD 传进来的）
static std::atomic<uint32_t>  g_hitWlvReqNext{0};
static std::atomic<uint32_t>  g_hitWlvLevelUp{0};


static int32_t Hooked_WlvReqNext(void* thiz, void* actor, int32_t level, void* method) {
    if (OkPtr(thiz)) {
        g_wlvWeapon.store(reinterpret_cast<uintptr_t>(thiz), std::memory_order_relaxed);
        g_wlvCurLevel.store(level, std::memory_order_relaxed);
        WlvRememberWeapon(thiz);
    }
    const uint32_t n = g_hitWlvReqNext.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 6) LOGI(TPL_LOG " wlv: ReqNext 命中#%u weapon=%p level=%d", n, thiz, level);
    if (!g_origWlvReqNext) return 0;
    bool ok = false; int32_t r = 0;
    FS_GUARDED("orig.Wlv.ReqNext", ok, { r = g_origWlvReqNext(thiz, actor, level, method); });
    return ok ? r : 0;
}


static void Hooked_WlvLevelUpWeapon(void* thiz, int32_t a, int32_t b, void* method) {
    WlvRememberWeapon(thiz);          // ★r31：真升级时把实例记下来（最可靠）
    const uint32_t n = g_hitWlvLevelUp.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 12) {
        LOGI(TPL_LOG " wlv: LevelUpWeapon(a=%d b=%d) inst=%p 记下的curLevel=%d 命中#%u",
             a, b, thiz, g_wlvCurLevel.load(std::memory_order_relaxed), n);
    }
    if (!g_origWlvLevelUpWeapon) return;
    GuardedVoid("orig.Wlv.LevelUpWeapon", [&]{ g_origWlvLevelUpWeapon(thiz, a, b, method); });
}

// ============ ★r31「武器升级」按钮：点一次 = 升一级 ============
//  取证（2026-10-29 真机，用户分解一把武器时的样本，pid 8734）：
//      wlv: LevelUpWeapon(a=1 b=0) inst=0x751e66fd1540  ⇒  wlv: OnWeaponSoulDataChanged level=N+1
//    连续命中的 5 次**全部**是 (a=1, b=0)，每次等级 +1
//    ⇒ `LevelUpWeapon(1, 0)` 就是游戏自己的「升一级」调用（属性由游戏内部应用）。
//  所以按钮不做任何「造经验/改字段」的花活：按游戏同样的入参、调同一个方法。
//  线程纪律：Unity 对象不能从 mod 线程碰 ⇒ 借已在跑的主线程锚点 `Killable.Update()` 当泵执行。
//  （跨线程状态 g_wlvClickPending / g_wlvWeaponInst 等定义在文件头 ③ 全局区）

// ★r31c（用户原话：「这个游戏武器是可以换的，你如果只是记下一个没用，你需要找到的是我当前武器」）
//   两条修正：
//    ① **不猜类名、不要求 klass 完全等于 FirearmsPowerUp** —— 游戏里传出来的武器对象是**别的类**
//       （实测 klass=0x751f5225eea0 ≠ FirearmsPowerUp 0x751f517bedd0，很可能就是武器实体／派生类）。
//       改用两层判定：**类继承链**（object_class → class_parent 逐级比对）+ **组件字段桥**
//       （实体上哪个字段的类型正好是 FirearmsPowerUp，就把它读出来）。
//    ② **点击时现场问"当前武器"**，不用缓存：`NEONPlayerState.GetAffixTargetWeapon()`（get_Coin 的 this
//       就是该单例，已被记住）。缓存只作兜底。
static bool WlvDerivesFrom(void* klass, void* base) {
    auto& api = GetApi();
    if (!OkPtr(klass) || !OkPtr(base)) return false;
    void* k = klass;
    for (int i = 0; i < 12 && OkPtr(k); ++i) {
        if (k == base) return true;
        if (!api.class_parent) break;
        void* p = api.class_parent(k);
        if (!OkPtr(p) || p == k) break;
        k = p;
    }
    return false;
}

static void* WlvClassOf(void* obj) {
    auto& api = GetApi();
    if (api.object_class && OkPtr(obj)) {
        void* c = api.object_class(obj);
        if (OkPtr(c)) return c;
    }
    uintptr_t k = 0;
    if (SafeReadU64Raw(reinterpret_cast<uintptr_t>(obj), &k) && k) return reinterpret_cast<void*>(k);
    return nullptr;
}

static const char* WlvKlassNameOf(void* klass) {
    auto& api = GetApi();
    return (api.class_name && OkPtr(klass)) ? api.class_name(klass) : "?";
}

// 把「游戏交给我们的武器相关对象」换成真正的 FirearmsPowerUp 实例：
//   直接是/继承自 FirearmsPowerUp ⇒ 原样返回；否则在它的字段里找 FirearmsPowerUp 组件（最多上溯 3 层父类）。
static void* WlvBridgeToPowerUp(void* obj) {
    auto& api = GetApi();
    if (!OkPtr(obj) || !OkPtr(g_clsFirearms)) return nullptr;
    void* cls = WlvClassOf(obj);
    if (WlvDerivesFrom(cls, g_clsFirearms)) return obj;
    if (!api.class_fields || !api.field_type || !api.field_offset) return nullptr;
    void* c = cls;
    for (int depth = 0; depth < 3 && OkPtr(c); ++depth) {
        void* iter = nullptr; void* fd = nullptr;
        while ((fd = api.class_fields(c, &iter)) != nullptr) {
            void* t = api.field_type(fd);
            if (!OkPtr(t)) continue;
            uintptr_t tc = 0;
            if (!SafeReadU64Raw(reinterpret_cast<uintptr_t>(t), &tc) || !tc) continue;
            if (!WlvDerivesFrom(reinterpret_cast<void*>(tc), g_clsFirearms)) continue;
            const int off = static_cast<int>(api.field_offset(fd));
            if (off <= 0 || off > 0x8000) continue;
            uintptr_t v = 0;
            if (!SafeReadU64Raw(reinterpret_cast<uintptr_t>(obj) + off, &v) || !v) continue;
            void* comp = reinterpret_cast<void*>(v);
            if (WlvDerivesFrom(WlvClassOf(comp), g_clsFirearms)) {
                LOGI(TPL_LOG " wlv: 字段桥命中 %s+0x%x → FirearmsPowerUp=%p",
                     api.field_name ? api.field_name(fd) : "?", off, comp);
                return comp;
            }
        }
        c = api.class_parent ? api.class_parent(c) : nullptr;
    }
    return nullptr;
}

static void WlvRememberWeapon(void* inst) {
    if (!OkPtr(inst)) return;
    void* comp = WlvBridgeToPowerUp(inst);
    static std::atomic<uint32_t> nr{0};
    const uint32_t n = nr.fetch_add(1, std::memory_order_relaxed) + 1;
    if (!comp) {
        if (n <= 8)
            LOGW(TPL_LOG " wlv: 收到对象 %p 类=%s（不是 FirearmsPowerUp，字段桥也没找到 ⇒ 丢弃，第%u次）",
                 inst, WlvKlassNameOf(WlvClassOf(inst)), n);
        return;
    }
    if (n <= 8)
        LOGI(TPL_LOG " wlv: 记下武器组件=%p（来源对象 %p 类=%s，第%u次）",
             comp, inst, WlvKlassNameOf(WlvClassOf(inst)), n);
    g_wlvWeaponInst.store(reinterpret_cast<uintptr_t>(comp), std::memory_order_relaxed);
    g_wlvWeaponKlass.store(reinterpret_cast<uintptr_t>(WlvClassOf(comp)), std::memory_order_relaxed);
}

static void WlvRememberPlayerState(void* thiz) {
    if (!OkPtr(thiz) || !g_clsPlayerState) return;
    if (!WlvDerivesFrom(WlvClassOf(thiz), g_clsPlayerState)) return;
    const uintptr_t prev = g_playerState.exchange(reinterpret_cast<uintptr_t>(thiz), std::memory_order_relaxed);
    if (prev != reinterpret_cast<uintptr_t>(thiz))
        LOGI(TPL_LOG " wlv: 记下 NEONPlayerState=%p（点击时用它的 GetAffixTargetWeapon 问当前武器）", thiz);
}

// 实例存活校验：对象头 klass 必须与捕获时一致（防已释放/被复用的内存被当武器用）
static bool WlvWeaponAlive(void* inst) {
    if (!OkPtr(inst)) return false;
    const uintptr_t want = g_wlvWeaponKlass.load(std::memory_order_relaxed);
    uintptr_t klass = 0;
    if (!SafeReadU64Raw(reinterpret_cast<uintptr_t>(inst), &klass)) return false;
    if (!klass) return false;
    return want ? (klass == want) : true;
}

// 主线程：现场问出「当前武器」（先玩家状态 getter，再 HUD getter，最后缓存兜底）
static void* WlvResolveWeaponNow() {
    auto& api = GetApi();
    // ① NEONPlayerState.GetAffixTargetWeapon()
    void* ps = reinterpret_cast<void*>(g_playerState.load(std::memory_order_relaxed));
    if (OkPtr(ps) && g_miAffixTargetWeapon && g_codeAffixTargetWeapon && WlvDerivesFrom(WlvClassOf(ps), g_clsPlayerState)) {
        typedef void* (*GetObj0_t)(void*, void*);
        void* w = GuardedOr<void*>("ps.getAffixTargetWeapon", nullptr,
                                   [&]{ return reinterpret_cast<GetObj0_t>(g_codeAffixTargetWeapon)(ps, g_miAffixTargetWeapon); });
        if (OkPtr(w)) {
            void* comp = WlvBridgeToPowerUp(w);
            if (comp) { LOGI(TPL_LOG " wlv: 当前武器（玩家状态）=%p 源对象类=%s", comp, WlvKlassNameOf(WlvClassOf(w))); return comp; }
        }
    }
    // ①b NEONPlayerState.get_GunCore()
    if (OkPtr(ps) && g_miGunCore && g_codeGunCore && WlvDerivesFrom(WlvClassOf(ps), g_clsPlayerState)) {
        typedef void* (*GetObj0b_t)(void*, void*);
        void* w = GuardedOr<void*>("ps.get_GunCore", nullptr,
                                   [&]{ return reinterpret_cast<GetObj0b_t>(g_codeGunCore)(ps, g_miGunCore); });
        if (OkPtr(w)) {
            void* comp = WlvBridgeToPowerUp(w);
            if (comp) { LOGI(TPL_LOG " wlv: 当前武器（GunCore）=%p 源对象类=%s", comp, WlvKlassNameOf(WlvClassOf(w))); return comp; }
        }
    }
    (void)api;
    // ② HUD 的 GetCurrentHudWeapon()
    void* ui = reinterpret_cast<void*>(g_uiWeaponLevelInst.load(std::memory_order_relaxed));
    if (OkPtr(ui) && g_origUiGetHudWeapon && UiIsAlive(ui)) {
        void* w = GuardedOr<void*>("ui.getCurrentHudWeapon", nullptr,
                                   [&]{ return g_origUiGetHudWeapon(ui, g_miUiGetHudWeapon); });
        void* comp = WlvBridgeToPowerUp(w);
        if (comp) { LOGI(TPL_LOG " wlv: 当前武器（HUD）=%p", comp); return comp; }
    }
    // ③ 缓存兜底
    void* cached = reinterpret_cast<void*>(g_wlvWeaponInst.load(std::memory_order_relaxed));
    if (OkPtr(cached) && WlvDerivesFrom(WlvClassOf(cached), g_clsFirearms) && WlvWeaponAlive(cached)) return cached;
    return nullptr;
}

// Killable.Update() -> Void（argc=0，每只活体每帧必经）：武器升级按钮的主线程执行泵
//   ★ 必须保留：Unity 对象只能在游戏线程碰，按钮点击后由这里当拍执行 LevelUpWeapon，
//     否则要等 HUD 刷新/切换武器才生效（实测：删掉本泵后点击只置 pending，切武器才升级）。
static void Hooked_KillableUpdate(void* thiz, void* method) {
    if (g_wlvClickPending.load(std::memory_order_relaxed)) WlvTryExecuteClick();
    if (!g_origKillableUpdate) return;
    GuardedVoid("orig.Killable.Update", [&]{ g_origKillableUpdate(thiz, method); });
}

// 只在主线程（Killable.Update / UiWeaponLevel.RefreshWeaponSoulExp 钩子体内）调用
static void WlvTryExecuteClick() {
    if (!g_wlvClickPending.load(std::memory_order_acquire)) return;
    const int64_t now = NowMonoMs();
    if (!g_origWlvLevelUpWeapon) {
        if (now - g_wlvClickAtMs.load(std::memory_order_relaxed) > 30000) {
            g_wlvClickPending.store(0, std::memory_order_release);
            LOGW(TPL_LOG " wlv: 点击放弃（30s 内 trampoline 没就位）");
        }
        return;
    }
    void* inst = WlvResolveWeaponNow();
    if (!inst) {
        if (now - g_wlvClickAtMs.load(std::memory_order_relaxed) > 30000) {
            g_wlvClickPending.store(0, std::memory_order_release);
            LOGW(TPL_LOG " wlv: 点击放弃（30s 内没拿到武器）HUD实例=%p 缓存实例=%p clsFirearms=%p",
                 reinterpret_cast<void*>(g_uiWeaponLevelInst.load(std::memory_order_relaxed)),
                 reinterpret_cast<void*>(g_wlvWeaponInst.load(std::memory_order_relaxed)), g_clsFirearms);
        }
        return;
    }
    g_wlvClickPending.store(0, std::memory_order_release);
    // ★r31d：实证 a=1 只是「加 1 点经验」⇒ 要升一级就必须喂够：delta = needExp - exp（至少 1）
    const int32_t lvl = g_wlvLevel.load(std::memory_order_relaxed);
    const int32_t need = g_wlvNeedExp.load(std::memory_order_relaxed);
    const int32_t cur = g_wlvExp.load(std::memory_order_relaxed);
    const int32_t maxLv = g_wlvMaxLevel.load(std::memory_order_relaxed);
    if (maxLv > 0 && lvl >= maxLv) {
        LOGI(TPL_LOG " wlv: 点击忽略 —— 已满级 level=%d/%d", lvl, maxLv);
        return;
    }
    int32_t delta = (need > 0) ? (need - cur) : 1;
    if (delta < 1) delta = 1;
    if (delta > 100000) delta = 100000;
    LOGI(TPL_LOG " wlv: 点击执行 → LevelUpWeapon(经验+%d, 0) inst=%p 当前 level=%d exp=%d/%d",
         delta, inst, lvl, cur, need);
    // ★沿用游戏自己那次调用的 MethodInfo（非 generic 方法，但给对总比给 nullptr 稳）
    void* mi = g_miWlvLevelUpWeapon;
    bool fired = false;
    GuardedVoid("wlv.click.levelup", [&]{
        g_origWlvLevelUpWeapon(inst, delta, 0, mi);
        fired = true;
    });
    if (fired) {
        const uint32_t n = g_wlvUpOk.fetch_add(1, std::memory_order_relaxed) + 1;
        LOGI(TPL_LOG " wlv: 点击升级已下发 #%u（等 OnWeaponSoulDataChanged level=N+1）", n);
    } else {
        LOGW(TPL_LOG " wlv: 点击升级调用被护栏拦下（本次未生效）inst=%p", inst);
    }
}


// ---- ⑥ 只读探针：把等级/经验相关方法的真实入口地址打出来（不挂钩、不改参数）----
//  用法：adb shell setprop debug.starry.nhsy2_wlv_probe 1 → 冷启 → 日志里 `wlvprobe:` 行；
//  随后用 root 从 /proc/<pid>/mem 按地址 dump 一段字节，本地反汇编判断"路线到底走哪个函数"。
//  ★ 为什么需要它：r29d 实测 needExp 恒 60，说明游戏升级流程**没有**走
//    SoulLevelConfig.GetLevelUpRequireExp(1) / UpgradeRules.get_ExpRequireMultiplier，
//    继续猜只会浪费你的时间 ⇒ 先取真实地址，静态看清调用关系再改。
static std::atomic<bool> g_wlvProbeDone{false};

// ---- 只读探针 v2 的辅助：把 MethodInfo/FieldInfo 的签名渲染出来 ----
//   Il2CppType 布局：+0 data / +8 位域(attrs:16, type:8, num_mods:6, byref:1, pinned:1)
//   ⇒ type 枚举在 flags>>16 的低 8 位，byref 在 flags>>30。
static const char* WlvTypeName(uint8_t t) {
    switch (t) {
        case 0x01: return "void";    case 0x02: return "bool";   case 0x03: return "char";
        case 0x04: return "sbyte";   case 0x05: return "byte";   case 0x06: return "short";
        case 0x07: return "ushort";  case 0x08: return "int";    case 0x09: return "uint";
        case 0x0a: return "long";    case 0x0b: return "ulong";  case 0x0c: return "float";
        case 0x0d: return "double";  case 0x0e: return "string"; case 0x0f: return "ptr";
        case 0x10: return "byref";   case 0x11: return "struct"; case 0x12: return "class";
        case 0x13: return "var";     case 0x14: return "array";  case 0x15: return "geninst";
        case 0x18: return "intptr";  case 0x19: return "uintptr";case 0x1c: return "object";
        case 0x1d: return "szarray"; case 0x1e: return "mvar";   default:   return "?";
    }
}

static void WlvTypeBrief(void* t, char* out, size_t cap) {
    if (!out || cap < 4) return;
    out[0] = 0;
    if (!t) { std::snprintf(out, cap, "-"); return; }
    uint32_t flags = 0;
    if (!SafeReadU32Raw(reinterpret_cast<uintptr_t>(t) + 8, &flags)) {
        std::snprintf(out, cap, "raw=%x", (unsigned)flags);
        return;
    }
    const uint8_t ty = static_cast<uint8_t>((flags >> 16) & 0xFF);
    const bool byref = ((flags >> 30) & 1) != 0;
    std::snprintf(out, cap, "%s%s", WlvTypeName(ty), byref ? "&" : "");
}

// 只读：把某个类的全部方法（名字 + 参数类型 + 参数个数）打进日志。
//   ★不碰游戏状态、不调任何游戏方法；MethodInfo* 不是托管堆对象 ⇒ 只做裸读。
// 只读：按关键词扫出类名（用于「先找到类，再 dump 它的方法」）
static void WlvScanClasses(const char* key, int cap) {
    auto& api = GetApi();
    if (!api.ready || !api.domain_get || !api.domain_assemblies || !api.assembly_image
        || !api.image_class_count || !api.image_class || !api.class_name) {
        LOGW(TPL_LOG " wlvdump: 类扫描 API 不全，跳过（key=%s）", key ? key : "");
        return;
    }
    void* dom = api.domain_get();
    if (!OkPtr(dom)) { LOGW(TPL_LOG " wlvdump: domain 为空，跳过类扫描"); return; }
    size_t asmN = 0;
    void** asms = api.domain_assemblies(dom, &asmN);
    int hit = 0, scanned = 0;
    for (size_t a = 0; a < asmN && hit < cap; ++a) {
        const void* img = api.assembly_image(asms[a]);
        if (!img) continue;
        const uint32_t cc = api.image_class_count(const_cast<void*>(img));
        for (uint32_t i = 0; i < cc && hit < cap; ++i) {
            void* k = api.image_class(const_cast<void*>(img), i);
            if (!OkPtr(k)) continue;
            const char* nm = api.class_name(k);
            ++scanned;
            if (nm && key && std::strstr(nm, key)) {
                const char* nsp = api.class_namespace ? api.class_namespace(k) : "";
                LOGI(TPL_LOG " wlvdump: CLASS %s.%s k=%p", nsp ? nsp : "", nm, k);
                ++hit;
            }
        }
    }
    LOGI(TPL_LOG " wlvdump: 类扫描 key=%s 命中=%d 扫描类=%d 程序集=%zu", key ? key : "", hit, scanned, asmN);
}

// 只读：把某个方法的**代码字节**打进日志（本机读不到 /proc/pid/mem ⇒ 只能进程自报）。
//   用法：本地用 capstone 反汇编这串 hex；`bl` 的目标是绝对地址，可与同样打印出来的
//   `code=0x…` 相互对上 ⇒ 能确定「谁调谁」。
static void WlvDumpCode(const char* ns, const char* clsName, const char* mName, int argc, int nbytes) {
    auto& api = GetApi();
    if (!api.ready) return;
    void* k = FindClassNs(ns, clsName);
    if (!OkPtr(k)) k = api.FindClassByShortName(clsName);
    if (!OkPtr(k)) { LOGW(TPL_LOG " wlvcode: 类未找到 %s", clsName); return; }
    void* mi = api.GetMethod(k, mName, argc);
    if (!mi) { LOGW(TPL_LOG " wlvcode: 方法未找到 %s.%s(%d)", clsName, mName, argc); return; }
    uintptr_t code = 0;
    if (!SafeReadU64Raw(reinterpret_cast<uintptr_t>(mi), &code) || !code) {
        LOGW(TPL_LOG " wlvcode: methodPointer 为空 %s.%s(%d)", clsName, mName, argc);
        return;
    }
    char hex[1024];
    int off = 0;
    hex[0] = 0;
    for (int i = 0; i < nbytes && off < (int)sizeof(hex) - 3; i += 4) {
        uint32_t w = 0;
        if (!SafeReadU32Raw(code + static_cast<uintptr_t>(i), &w)) break;
        off += std::snprintf(hex + off, sizeof(hex) - static_cast<size_t>(off), "%08x", w);
    }
    LOGI(TPL_LOG " wlvcode: %s.%s(%d) code=0x%lx %s", clsName, mName, argc,
         (unsigned long)code, hex);
}

static void WlvDumpMethods(const char* ns, const char* clsName, int cap) {
    auto& api = GetApi();
    if (!api.ready || !api.class_methods || !api.method_get_name) return;
    void* k = FindClassNs(ns, clsName);
    if (!OkPtr(k)) k = api.FindClassByShortName(clsName);
    if (!OkPtr(k)) { LOGW(TPL_LOG " wlvdump: 类未找到 %s", clsName); return; }
    void* iter = nullptr; void* mi = nullptr; int n = 0;
    while ((mi = api.class_methods(k, &iter)) != nullptr && n < cap) {
        const char* nm = api.method_get_name(mi);
        const int pc = api.method_param_count ? static_cast<int>(api.method_param_count(mi)) : -1;
        char sig[192];
        int off = 0;
        sig[0] = 0;
        for (int i = 0; i < pc && i < 8; ++i) {
            char tb[32];
            WlvTypeBrief(api.method_param ? api.method_param(mi, static_cast<uint32_t>(i)) : nullptr,
                         tb, sizeof(tb));
            const int w = std::snprintf(sig + off, sizeof(sig) - static_cast<size_t>(off),
                                        "%s%s", i ? "," : "", tb);
            if (w > 0) off += w;
            if (static_cast<size_t>(off) >= sizeof(sig) - 1) break;
        }
        char rt[32];
        WlvTypeBrief(api.method_ret_type ? api.method_ret_type(mi) : nullptr, rt, sizeof(rt));
        // ★MethodInfo+0 = methodPointer（代码地址）；用 ModOff 换成「模块+RVA」，
        //   便于离线反汇编 —— 本机（雷电模拟器/ARM 翻译）**读不到 /proc/pid/mem**（EIO），
        //   所以只能由进程自己把地址报出来，再按 RVA 反汇编磁盘上的 so。
        uintptr_t code = 0;
        char offbuf[96] = "-";
        if (SafeReadU64Raw(reinterpret_cast<uintptr_t>(mi), &code) && code) ModOff(code, offbuf, sizeof(offbuf));
        LOGI(TPL_LOG " wlvdump: %s %s.%s(%s) argc=%d mi=%p code=%s",
             rt, clsName, nm ? nm : "?", sig, pc, mi, offbuf);
        ++n;
    }
    LOGI(TPL_LOG " wlvdump: %s 方法总数(截断上限 %d)=%d", clsName, cap, n);
}

static void WlvDumpFields(const char* ns, const char* clsName, int cap) {
    auto& api = GetApi();
    if (!api.ready || !api.class_fields || !api.field_name) return;
    void* k = FindClassNs(ns, clsName);
    if (!OkPtr(k)) k = api.FindClassByShortName(clsName);
    if (!OkPtr(k)) { LOGW(TPL_LOG " wlvdump: 类未找到 %s", clsName); return; }
    void* iter = nullptr; void* fi = nullptr; int n = 0;
    while ((fi = api.class_fields(k, &iter)) != nullptr && n < cap) {
        const char* nm = api.field_name(fi);
        char tb[32];
        WlvTypeBrief(api.field_type ? api.field_type(fi) : nullptr, tb, sizeof(tb));
        LOGI(TPL_LOG " wlvdump: F %s.%s : %s fi=%p", clsName, nm ? nm : "?", tb, fi);
        ++n;
    }
    LOGI(TPL_LOG " wlvdump: %s 字段总数(截断上限 %d)=%d", clsName, cap, n);
}

static void WlvProbeDump() {
    auto& api = GetApi();
    if (!api.ready) return;
    struct Item { const char* ns; const char* cls; const char* m; int argc; };
    static const Item items[] = {
        {"NEON.Game.LootSystem", "SoulLevelConfig", "GetDecomposeExp", 1},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "GetLevelUpRequireExp", 1},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "GetLevelUpRequireExp", 2},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "GetLevelUpRequireExp", 3},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "ProcessExpGain", 4},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "ProcessExpGain", 5},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "GetMaxLevel", 0},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "IsMaxLevel", 1},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "IsMaxLevel", 2},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "get_ExpRequireMultiplier", 0},
        {"NEON.Game.LootSystem", "SoulLevelConfig", "get_LevelIncrease", 0},
        {"NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "GetRequiredExpForNextLevel", 2},
        {"NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "LevelUpWeapon", 2},
        {"NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "LevelUpWeaponCore", 3},
        {"NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "IsSoulMaxLevel", 1},
        {"NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "EnsureSoulDataInitialized", 0},
        {"", "UpgradeRules", "get_ExpRequireMultiplier", 0},
        {"", "UpgradeRules", "get_MaxLevel", 0},
    };
    for (size_t i = 0; i < sizeof(items)/sizeof(items[0]); ++i) {
        void* k = FindClassNs(items[i].ns, items[i].cls);
        if (!OkPtr(k)) k = api.FindClassByShortName(items[i].cls);
        if (!OkPtr(k)) { LOGW(TPL_LOG " wlvprobe: 类未找到 %s", items[i].cls); continue; }
        void* mi = api.GetMethod(k, items[i].m, items[i].argc);
        if (!OkPtr(mi)) { LOGW(TPL_LOG " wlvprobe: 方法未找到 %s.%s(%d)", items[i].cls, items[i].m, items[i].argc); continue; }
        char offbuf[96];
        ModOff(reinterpret_cast<uintptr_t>(mi), offbuf, sizeof(offbuf));
        LOGI(TPL_LOG " wlvprobe: %s.%s(%d) mi=%p %s", items[i].cls, items[i].m, items[i].argc, mi, offbuf);
    }

    // ★r31 探针 v2（debug.starry.nhsy2_wlv_probe=2）：枚举方法/字段，
    //   目的＝找「给武器加 Soul 经验」的那个入口（要标量参数、能安全跨 ABI 调）。
    char pb2[PROP_VALUE_MAX] = {0};
    const int pn2 = __system_property_get("debug.starry.nhsy2_wlv_probe", pb2);
    const int lvl = (pn2 > 0) ? atoi(pb2) : 0;
    if (lvl >= 2) {
        WlvDumpMethods("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", 220);
        WlvDumpFields ("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", 80);
        WlvDumpMethods("NEON.Game.LootSystem", "SoulLevelConfig", 60);
        WlvDumpFields ("NEON.Game.LootSystem", "SoulLevelConfig", 20);
        // ★r31：找「给武器加 Soul 经验 / 触发升级」的入口 —— 先按类名扫，再逐个 dump 方法
        WlvScanClasses("Soul", 60);
    }
    if (lvl >= 3) {
        WlvDumpMethods("NEON.Game.LootSystem", "SoulGunLevelUpList", 80);
        WlvDumpMethods("NEON.Game", "SoulRewardRoomManager", 80);
        // ★r31：找「当前武器」的取法（按钮要拿到手上那把武器的实例）
        WlvDumpMethods("NEON.Game.Managers", "NEONPlayerState", 300);
        WlvDumpMethods("NEON.UI", "UiWeaponLevel", 40);
    }
    if (lvl >= 4) {
        // 代码字节 dump（256 B / 方法）：本地 capstone 反汇编判定升级链路
        WlvDumpCode("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "LevelUpWeapon", 2, 384);
        WlvDumpCode("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "LevelUpWeaponCore", 3, 384);
        WlvDumpCode("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "GetRequiredExpForNextLevel", 2, 256);
        WlvDumpCode("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "IsSoulMaxLevel", 1, 192);
        WlvDumpCode("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "OnWeaponSoulDataChanged", 5, 256);
        WlvDumpCode("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "EnsureSoulDataInitialized", 0, 192);
        WlvDumpCode("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "GetSoulUpgradeRules", 0, 192);
        WlvDumpCode("NEON.Game.LootSystem", "SoulLevelConfig", "ProcessExpGain", 4, 384);
        WlvDumpCode("NEON.Game.LootSystem", "SoulLevelConfig", "ProcessExpGain", 5, 512);
        WlvDumpCode("NEON.Game.LootSystem", "SoulLevelConfig", "GetLevelUpRequireExp", 2, 192);
    }
}




// ============================================================================
//  ⑥.9 解锁全部角色（本地门控，可回退）
//  —— 复用正式版「解锁标准版」的门控机制：StandardEditionClientAccess.CanUse /
//     Evaluate 是「角色（StandardEditionFeature.Character）」付费门禁的总闸；
//     开关关闭时原样转发 orig ⇒ 门控恢复原状（可回退）。
// ============================================================================
static const int kHookDepthMax = 8;
static thread_local int t_stdDepth = 0;

static bool StdDepthEnter(const char* tag) {
    if (t_stdDepth < kHookDepthMax) { ++t_stdDepth; return true; }
    static std::atomic<uint32_t> once{0};
    if (once.fetch_add(1, std::memory_order_relaxed) < 6U) {
        LOGW(TPL_LOG " %s SELF-RECURSION depth>%d — 直接返回功能开启值", tag, kHookDepthMax);
    }
    return false;
}
static void StdDepthLeave() { if (t_stdDepth > 0) --t_stdDepth; }

#define STD_GATE0(NAME)                                                      \
    static bool (*g_orig_##NAME)(void*) = nullptr;                           \
    static bool Hooked_##NAME(void* method) {                                \
        if (!StdDepthEnter(#NAME)) return true;                              \
        const bool r = GuardedOr<bool>(#NAME, false, [&]{ return g_orig_##NAME ? g_orig_##NAME(method) : false; }); \
        StdDepthLeave();                                                     \
        if (!g_chars.load()) return r;                                       \
        g_hitChar.fetch_add(1, std::memory_order_relaxed);                   \
        return true;                                                         \
    }
#define STD_GATE1(NAME)                                                      \
    static bool (*g_orig_##NAME)(intptr_t, void*) = nullptr;                 \
    static bool Hooked_##NAME(intptr_t a0, void* method) {                   \
        if (!StdDepthEnter(#NAME)) return true;                              \
        const bool r = GuardedOr<bool>(#NAME, false, [&]{ return g_orig_##NAME ? g_orig_##NAME(a0, method) : false; }); \
        StdDepthLeave();                                                     \
        if (!g_chars.load()) return r;                                       \
        g_hitChar.fetch_add(1, std::memory_order_relaxed);                   \
        return true;                                                         \
    }
#define STD_GATE2(NAME)                                                      \
    static bool (*g_orig_##NAME)(intptr_t, intptr_t, void*) = nullptr;       \
    static bool Hooked_##NAME(intptr_t a0, intptr_t a1, void* method) {      \
        if (!StdDepthEnter(#NAME)) return true;                              \
        const bool r = GuardedOr<bool>(#NAME, false, [&]{ return g_orig_##NAME ? g_orig_##NAME(a0, a1, method) : false; }); \
        StdDepthLeave();                                                     \
        if (!g_chars.load()) return r;                                       \
        g_hitChar.fetch_add(1, std::memory_order_relaxed);                   \
        return true;                                                         \
    }
#define STD_GATE3(NAME)                                                      \
    static bool (*g_orig_##NAME)(intptr_t, intptr_t, intptr_t, void*) = nullptr; \
    static bool Hooked_##NAME(intptr_t a0, intptr_t a1, intptr_t a2, void* method) { \
        if (!StdDepthEnter(#NAME)) return true;                              \
        const bool r = GuardedOr<bool>(#NAME, false, [&]{ return g_orig_##NAME ? g_orig_##NAME(a0, a1, a2, method) : false; }); \
        StdDepthLeave();                                                     \
        if (!g_chars.load()) return r;                                       \
        g_hitChar.fetch_add(1, std::memory_order_relaxed);                   \
        return true;                                                         \
    }
#define STD_EVAL0(NAME)                                                      \
    static int32_t (*g_orig_##NAME)(void*) = nullptr;                        \
    static int32_t Hooked_##NAME(void* method) {                             \
        if (!StdDepthEnter(#NAME)) return g_allowedEnum.load();              \
        const int32_t r = GuardedOr<int32_t>(#NAME, 0, [&]{ return g_orig_##NAME ? g_orig_##NAME(method) : 0; }); \
        StdDepthLeave();                                                     \
        if (!g_chars.load()) return r;                                       \
        g_hitChar.fetch_add(1, std::memory_order_relaxed);                   \
        return g_allowedEnum.load();                                         \
    }
#define STD_EVAL1(NAME)                                                      \
    static int32_t (*g_orig_##NAME)(intptr_t, void*) = nullptr;              \
    static int32_t Hooked_##NAME(intptr_t a0, void* method) {                \
        if (!StdDepthEnter(#NAME)) return g_allowedEnum.load();              \
        const int32_t r = GuardedOr<int32_t>(#NAME, 0, [&]{ return g_orig_##NAME ? g_orig_##NAME(a0, method) : 0; }); \
        StdDepthLeave();                                                     \
        if (!g_chars.load()) return r;                                       \
        g_hitChar.fetch_add(1, std::memory_order_relaxed);                   \
        return g_allowedEnum.load();                                         \
    }
#define STD_EVAL2(NAME)                                                      \
    static int32_t (*g_orig_##NAME)(intptr_t, intptr_t, void*) = nullptr;    \
    static int32_t Hooked_##NAME(intptr_t a0, intptr_t a1, void* method) {   \
        if (!StdDepthEnter(#NAME)) return g_allowedEnum.load();              \
        const int32_t r = GuardedOr<int32_t>(#NAME, 0, [&]{ return g_orig_##NAME ? g_orig_##NAME(a0, a1, method) : 0; }); \
        StdDepthLeave();                                                     \
        if (!g_chars.load()) return r;                                       \
        g_hitChar.fetch_add(1, std::memory_order_relaxed);                   \
        return g_allowedEnum.load();                                         \
    }

// 复用正式版「解锁标准版」的完整门控集合：角色解锁走 StandardEditionFeature.Character
STD_GATE1(Std_CanUse)
STD_EVAL2(Std_ClientEvaluate)
STD_EVAL0(Std_ClientEvalDiffEditing)
STD_GATE0(Std_CanAdvanceBossProgress)
STD_GATE1(Std_IsFreeBoss)
STD_GATE1(Std_CanViewBoss)
STD_GATE3(Std_ClientResolveRunAccess)

// 角色解锁数据层：LoginService 单例的三个权益布尔（与正式版解锁标准版一致）
static void PushCharacterUnlockEntitlement() {
    if (!g_chars.load()) return;
    if (!g_clsLoginSvc) return;
    void* inst = GetApi().StaticRefField(g_clsLoginSvc, "Instance");
    if (!OkPtr(inst)) return;
    SafeWriteU8(inst, g_offFullGameUnlocked.load(), 1);
    SafeWriteU8(inst, g_offLegacyStdOwned.load(), 1);
    SafeWriteU8(inst, g_offStdDlcOwned.load(), 1);
}



// ---- 6.6 移动 / 跳跃：无限跳（PlayerActor.get_FinalMultipleJumpCountLimit / get_MultipleJumpCountLimit）----
static int32_t Hooked_GetFinalJumpLimit(void* thiz, void* method) {
    const int32_t r = GuardedOr<int32_t>("orig.get_FinalMultipleJumpCountLimit", 0, [&]{ return g_origGetFinalJumpLimit ? g_origGetFinalJumpLimit(thiz, method) : 0; });
    if (!g_jump.load()) return r;
    const uint32_t n = g_hitJump.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 5) LOGI(TPL_LOG " jump probe #%u FinalMultipleJumpCountLimit %d -> 99", n, r);
    return r > 99 ? r : 99;
}

static int32_t Hooked_GetJumpLimit(void* thiz, void* method) {
    const int32_t r = GuardedOr<int32_t>("orig.get_MultipleJumpCountLimit", 0, [&]{ return g_origGetJumpLimit ? g_origGetJumpLimit(thiz, method) : 0; });
    if (!g_jump.load()) return r;
    const uint32_t n = g_hitJump.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 5) LOGI(TPL_LOG " jump probe #%u MultipleJumpCountLimit %d -> 99", n, r);
    return r > 99 ? r : 99;
}


static const HookSlot kSlots[] = {
    // 无敌
    {"Inv_DeductHP",   0, 0, "NEON.Game",         "Hearts",      "DeductHP", 2,
     (void*)Hooked_Hearts_DeductHP,    (void**)&g_origHeartsDeduct},
    {"Wlv_Pump",       0, 0, "NEON.Game",         "Killable",    "Update", 0,
     (void*)Hooked_KillableUpdate,     (void**)&g_origKillableUpdate},
    // 无限跳
    {"Jump_FinalLimit",0, 0, "NEON.Game.Actors",  "PlayerActor", "get_FinalMultipleJumpCountLimit", 0,
     (void*)Hooked_GetFinalJumpLimit, (void**)&g_origGetFinalJumpLimit},
    {"Jump_Limit",     0, 0, "NEON.Game.Actors",  "PlayerActor", "get_MultipleJumpCountLimit", 0,
     (void*)Hooked_GetJumpLimit,    (void**)&g_origGetJumpLimit},
    // 武器升级（按钮）
    {"Wlv_MaxLevel",   0, 0, "NEON.Game.LootSystem", "SoulLevelConfig", "GetMaxLevel", 0,
     (void*)Hooked_WlvMaxLevel,     (void**)&g_origWlvMaxLevel},
    {"Wlv_Changed",    0, 0, "NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "OnWeaponSoulDataChanged", 5,
     (void*)Hooked_WlvChanged,      (void**)&g_origWlvChanged},
    {"Wlv_EnsureInit", 0, 0, "NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "EnsureSoulDataInitialized", 0,
     (void*)Hooked_WlvEnsure,       (void**)&g_origWlvEnsure},
    {"Wlv_HudWeapon",  0, 0, "NEON.UI", "UiWeaponLevel", "GetCurrentHudWeapon", 0,
     (void*)Hooked_UiGetHudWeapon,  (void**)&g_origUiGetHudWeapon},
    {"Wlv_HudExp",     0, 0, "NEON.UI", "UiWeaponLevel", "RefreshWeaponSoulExp", 1,
     (void*)Hooked_UiRefreshSoulExp, (void**)&g_origUiRefreshSoulExp},
    {"Wlv_UiOnEnable", 0, 0, "NEON.UI", "UiWeaponLevel", "OnEnable", 0,
     (void*)Hooked_UiOnEnable,      (void**)&g_origUiOnEnable},
    {"Wlv_UiStart",    0, 0, "NEON.UI", "UiWeaponLevel", "Start", 0,
     (void*)Hooked_UiStart,         (void**)&g_origUiStart},
    {"Wlv_ReqNext",    0, 0, "NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "GetRequiredExpForNextLevel", 2,
     (void*)Hooked_WlvReqNext,      (void**)&g_origWlvReqNext},
    {"Wlv_LevelUpWeapon", 0, 0, "NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp", "LevelUpWeapon", 2,
     (void*)Hooked_WlvLevelUpWeapon, (void**)&g_origWlvLevelUpWeapon},
    // 解锁全部角色（复用标准版门控：角色解锁走 StandardEditionFeature.Character）
    {"Char_CanUse",      0, 0, "NEON.Framework.Login", "StandardEditionClientAccess", "CanUse", 1,
     (void*)Hooked_Std_CanUse, (void**)&g_orig_Std_CanUse},
    {"Char_ClientEval",  0, 0, "NEON.Framework.Login", "StandardEditionClientAccess", "Evaluate", 2,
     (void*)Hooked_Std_ClientEvaluate, (void**)&g_orig_Std_ClientEvaluate},
    {"Char_EvalDiffEdit",0, 0, "NEON.Framework.Login", "StandardEditionClientAccess", "EvaluateDifficultyEditing", 0,
     (void*)Hooked_Std_ClientEvalDiffEditing, (void**)&g_orig_Std_ClientEvalDiffEditing},
    {"Char_AdvBossProg", 0, 0, "NEON.Framework.Login", "StandardEditionClientAccess", "get_CanAdvanceBossProgress", 0,
     (void*)Hooked_Std_CanAdvanceBossProgress, (void**)&g_orig_Std_CanAdvanceBossProgress},
    {"Char_IsFreeBoss",  0, 0, "NEON.Framework.Login", "StandardEditionClientAccess", "IsFreeBoss", 1,
     (void*)Hooked_Std_IsFreeBoss, (void**)&g_orig_Std_IsFreeBoss},
    {"Char_CanViewBoss", 0, 0, "NEON.Framework.Login", "StandardEditionClientAccess", "CanViewBoss", 1,
     (void*)Hooked_Std_CanViewBoss, (void**)&g_orig_Std_CanViewBoss},
    {"Char_ResolveRun",  0, 0, "NEON.Framework.Login", "StandardEditionClientAccess", "ResolveRunAccess", 3,
     (void*)Hooked_Std_ClientResolveRunAccess, (void**)&g_orig_Std_ClientResolveRunAccess},
};
static const int kSlotsCount = (int)(sizeof(kSlots) / sizeof(kSlots[0]));
static_assert(kSlotsCount <= kSlotsMax,
              "kSlotsMax 小于槽位表长度 ⇒ 末尾槽位会被静默丢弃，请同步抬高 kSlotsMax");

//  ⑥.6 运行时字段偏移 / 枚举字面量解析（装钩时做一次；失败只降级）
// ============================================================================

//  ---- 6.6.0 静态字段读取的**保护区**包装（★ 2026-10-11 真机闪退根因） ----
//  事故：2000 包真机实测，点「无限跳」开关 → `feature[6] = 1` → SyncHooks →
//        ResolveOffsetsAndEnums，日志停在 `StandardEditionAccessResult.Allowed = 1`
//        之后，紧接着 `[THEMIS]: get signal 11` / tombstone。
//        addr2line（Android_nhsy2dbg.mk 出的带符号 so，代码布局与 release 逐字节一致）：
//          #07 mb_nativeSetFeature           MainModern.cpp:305
//          #06 ResolveOffsetsAndEnums        Games/nhsy2Mod.cpp:1630  ← 内联的 field_static_get
//          #05 SyncHooks                     Games/nhsy2Mod.cpp:1730
//          #04 libil2cpp.so+0x304d0e8        (il2cpp_field_static_get_value)
//        tombstone：`Cause: null pointer dereference`，`fault addr 0xb8`，
//        `memcpy(dst=0x7421e97fa0, src=0xb8, n=0x110)`。
//  根因：CostType 枚举表的第一项是 `value__` —— 它是**枚举的实例背衬字段**，
//        `il2cpp_class_get_field_from_name` 一样能取到，但它没有静态存储，
//        `il2cpp_field_static_get_value` 于是拿 `static_fields(NULL)+0xb8` 当源地址 ⇒ SIGSEGV。
//  铁律：**交给 `field_static_get` 的字段必须先确认是静态字段**；本模块的做法是
//        ①调用点白名单只列静态枚举字面量（见下方 kCTNames，已删 `value__`）；
//        ②每次读取都过 RunGuarded ⇒ 万一还有漏网的实例字段，退化成「跳过该项 + 一行日志」，
//          不会再让整个进程陪葬（本次事故时该调用不在任何保护区里，信号直接交回 themis）。
struct StaticGetJob { void* field; int32_t value; };

static void StaticGetThunk(void* arg) {
    StaticGetJob* j = reinterpret_cast<StaticGetJob*>(arg);
    GetApi().field_static_get(j->field, &j->value);
}

static bool StaticGetI32(const char* tag, void* field, int32_t* out) {
    if (!field || !out) return false;
    StaticGetJob job{field, 0};
    if (!RunGuarded(tag, StaticGetThunk, &job)) return false;
    *out = job.value;
    return true;
}

//  ★ 注意：保护区**不可嵌套**。`t_faultJmp` 是单层 thread_local jmpbuf，每个
//    RunGuarded/DobbyHookGuarded 进来都 `sigsetjmp` 覆盖它；若在内层 RunGuarded
//    返回之后再发生信号，siglongjmp 会跳到**已经返回的**内层栈帧 ⇒ 栈被毁。
//    所以加固只能逐调用点做（像本节这样），绝不能在已有保护区的函数外面再套一层。

static void ResolveOffsetsAndEnums() {
    if (!EnsureApi()) return;

    g_clsHearts = FindClassNs("NEON.Game", "Hearts");
    if (!g_clsHearts) g_clsHearts = GetApi().FindClassByShortName("Hearts");
    if (g_clsHearts) {
        g_offHeartsInv.store(GetApi().FieldOffset(g_clsHearts, "isInvincible"));
        g_offHeartsUnkill.store(GetApi().FieldOffset(g_clsHearts, "UnKillable"));
        LOGI(TPL_LOG " Hearts offsets: inv=0x%zX unkill=0x%zX",
             g_offHeartsInv.load(), g_offHeartsUnkill.load());
    } else {
        LOGW(TPL_LOG " class miss NEON.Game.Hearts — 无敌字段回写降级（仍返回 false）");
    }

    // ★r31「武器升级」按钮：武器类 + LevelUpWeapon 的 MethodInfo（供自带调用时当第 4 参）
    g_clsFirearms = FindClassNs("NEON.Game.PowerUps.ColdWeapon", "FirearmsPowerUp");
    if (!OkPtr(g_clsFirearms)) g_clsFirearms = GetApi().FindClassByShortName("FirearmsPowerUp");
    if (OkPtr(g_clsFirearms)) {
        g_miWlvLevelUpWeapon = GetApi().GetMethod(g_clsFirearms, "LevelUpWeapon", 2);
        LOGI(TPL_LOG " wlv: FirearmsPowerUp cls=%p LevelUpWeapon mi=%p（按钮升级用）",
             g_clsFirearms, g_miWlvLevelUpWeapon);
    } else {
        LOGW(TPL_LOG " class miss FirearmsPowerUp — 武器升级按钮将无法执行（其余功能不受影响）");
    }
    // ★r31：HUD（唯一能随时问出「当前武器」的地方）
    g_clsUiWeaponLevel = FindClassNs("NEON.UI", "UiWeaponLevel");
    if (!OkPtr(g_clsUiWeaponLevel)) g_clsUiWeaponLevel = GetApi().FindClassByShortName("UiWeaponLevel");
    if (OkPtr(g_clsUiWeaponLevel)) {
        g_miUiGetHudWeapon = GetApi().GetMethod(g_clsUiWeaponLevel, "GetCurrentHudWeapon", 0);
        LOGI(TPL_LOG " wlv: UiWeaponLevel cls=%p GetCurrentHudWeapon mi=%p", g_clsUiWeaponLevel, g_miUiGetHudWeapon);
    }
    // ★r31c：玩家状态单例 + 它的「当前武器」getter（get_Coin 钩子把单例记下来）
    g_clsPlayerState = FindClassNs("NEON.Game.Managers", "NEONPlayerState");
    if (!OkPtr(g_clsPlayerState)) g_clsPlayerState = GetApi().FindClassByShortName("NEONPlayerState");
    if (OkPtr(g_clsPlayerState)) {
        g_miAffixTargetWeapon = GetApi().GetMethod(g_clsPlayerState, "GetAffixTargetWeapon", 0);
        uintptr_t code = 0;
        if (OkPtr(g_miAffixTargetWeapon) && SafeReadU64Raw(reinterpret_cast<uintptr_t>(g_miAffixTargetWeapon), &code))
            g_codeAffixTargetWeapon = reinterpret_cast<void*>(code);
        LOGI(TPL_LOG " wlv: NEONPlayerState cls=%p GetAffixTargetWeapon mi=%p code=%p",
             g_clsPlayerState, g_miAffixTargetWeapon, g_codeAffixTargetWeapon);
        g_miGunCore = GetApi().GetMethod(g_clsPlayerState, "get_GunCore", 0);
        uintptr_t gc = 0;
        if (OkPtr(g_miGunCore) && SafeReadU64Raw(reinterpret_cast<uintptr_t>(g_miGunCore), &gc))
            g_codeGunCore = reinterpret_cast<void*>(gc);
        LOGI(TPL_LOG " wlv: NEONPlayerState.get_GunCore mi=%p code=%p", g_miGunCore, g_codeGunCore);
    } else {
        LOGW(TPL_LOG " class miss NEONPlayerState — 按钮只能退回 HUD/缓存取武器");
    }

    // 枚举字面量：StandardEditionAccessResult.Allowed
    void* kEnum = FindClassNs("NEON.Framework.Login", "StandardEditionAccessResult");
    if (!kEnum) kEnum = GetApi().FindClassByShortName("StandardEditionAccessResult");
    if (kEnum) {
        void* f = GetApi().class_get_field(kEnum, "Allowed");
        int32_t v = 0;
        if (StaticGetI32("StdAccessResult.Allowed", f, &v)) {
            if (v >= 0 && v < 16) {
                g_allowedEnum.store(v);
                LOGI(TPL_LOG " StandardEditionAccessResult.Allowed = %d", v);
            }
        }
    }

    // LoginService 单例字段（数据层兜底：直接置「已拥有标准版」）
    g_clsLoginSvc = FindClassNs("NEON.Framework.Login", "LoginService");
    if (g_clsLoginSvc) {
        g_offFullGameUnlocked.store(GetApi().FieldOffset(g_clsLoginSvc, "_isFullGameUnlocked"));
        g_offLegacyStdOwned.store(GetApi().FieldOffset(g_clsLoginSvc, "_legacyStandardOwned"));
        g_offStdDlcOwned.store(GetApi().FieldOffset(g_clsLoginSvc, "_standardDlcOwned"));
        LOGI(TPL_LOG " LoginService offsets: fullGame=0x%zX legacy=0x%zX dlc=0x%zX",
             g_offFullGameUnlocked.load(), g_offLegacyStdOwned.load(), g_offStdDlcOwned.load());
    }
}

//  ⑦ 分组安装 + 懒装（全开关关 = 0 hook）
// ============================================================================
static int InstallAllHooks() {
    int ok = 0, dead = 0;
    for (int i = 0; i < kSlotsCount && i < kSlotsMax; ++i) {
        if (g_slotDead[i]) { ++dead; continue; }
        g_lastFatal = false;
        if (HookSlotInstall(kSlots[i])) {
            ++ok;
        } else if (g_lastFatal) {
            g_slotDead[i] = true;
            LOGW(TPL_LOG " slot[%d] %s 已熔断（装钩期致命信号），本次会话不再重试",
                 i, kSlots[i].tag);
        }
    }
    LOGI(TPL_LOG " install pass: ok=%d dead=%d/%d", ok, dead, kSlotsCount);
    if (g_installSkip.load() > 0) {
        LOGI(TPL_LOG " install skip: %d 个槽位因「入口形态不安全」主动跳过"
                     "（转发器/短函数；避免 Dobby 16 字节补丁改写邻居入口）",
             g_installSkip.load());
    }
    // ★ r11 无限水晶：`SpriteManager.GetCrystalSpriteCount` 是 8 字节 veneer（上面会被
    //   主动跳过）⇒ 改为挂它的目标（共享实现），只拦 veneer 里那个选择子的调用。
    //  ★ 必须**无条件**挂载：装钩只在「首次有任一功能开启」时跑一次，而用户可能
    //    进游戏后才打开无限水晶（g_installPassDone 已置位 ⇒ 永远不会再装）。
    //    行为闸在钩子内部按 g_crystal 实时判断。
    if (ok > 0) g_anyHooked.store(true);
    return ok;
}

static bool AnyFeatureOn() {
    return g_inv.load() || g_jump.load() || g_wlv.load() || g_chars.load();
}

/* ★r20：把「首次装钩」推迟到启动后 N ms（`setprop debug.starry.nhsy2_hook_delay_ms`，默认 10000）。
 *   动机：本底包上任何 il2cpp 方法代码补丁都会让游戏在 `Neon Abyss v…` 之后约 3.8 s **干净退出**
 *   （分级实测：L4/L5 零或单个 libc 补丁存活；L6 只加 3 个登录补丁即退出；65 个功能钩同样退出；
 *   而钩子集合与 r19 逐项相同 ⇒ 新加的是**代码完整性校验**）。
 *   若该校验是**一次性**的，把装钩推到它之后再落即可既保住功能又不触发。Tick 每拍都会重调
 *   SyncHooks，所以只是晚装、不会漏装（判据：`install pass: ok=69` 且进程存活）。 */
static long long HookDelayMs() {
    static std::atomic<int> cached{-1};
    int v = cached.load();
    if (v >= 0) return v;
    char buf[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.nhsy2_hook_delay_ms", buf);
    /* ★r20c 收官定案：**默认 0**（立即装钩）。实测 2026-10-17：默认 10000 会把 69 钩推到 themis 装载之后
     *   （+10.5s），那时装钩必 SEGV_ACCERR（ok=67 少 2 槽 + 进程死）；而 +5s（il2cpp 刚就绪、themis 未载）
     *   装钩 69/72 全中且无崩溃 —— 用户 L3 实测即此配置。 */
    v = (n > 0) ? atoi(buf) : 0;
    if (v < 0) v = 0;
    cached.store(v);
    return v;
}
static bool HookInstallTimeReached() {
    if (HookDelayMs() <= 0) return true;
    static std::atomic<long long> t0{0};
    const long long now = NowMonoMs();
    long long s = t0.load();
    if (s == 0) { t0.store(now); s = now; }
    return (now - s) >= HookDelayMs();
}

static void ClearSoftDirty(const char* why);   // ★r20 前置声明（定义见 §⑦.6e）
static void ReProtectExecPages(const char* why);   // ★r20 前置声明（定义见 §⑦.6e）
static bool FreezeThemisWatchdog();                 // ★r20 前置声明（定义见 §⑦.6f）
static std::atomic<bool> g_watchdogFrozen{false};    // ★r20 前置定义（SyncHooks 闸门要用）
static bool ThemisWatchdogNeutralized();             // ★r20b 前置声明（定义见 §⑦.6g）
static void FlushThreadRecords(const char* why);     // ★r20b 前置声明（定义见 §⑦.6g）
static std::atomic<int> g_ntMode{0};                 // ★r20b pthread_create 闸模式（0=只记账/1=拒全部/2=拒一个偏移）
static std::atomic<int> g_tcRefused{0};              // ★r20b 已被拒绝出生的 themis 线程数
static void FlushExitGuardRecords(const char* why);  // ★r20c 前置声明（定义见 §⑦.6h）
static std::atomic<int> g_exitGuardMode{0};          // ★r20c exit_group 闸模式（0=不装/1=RET_LOG/2=RET_TRAP）

/* ★r28：SyncHooks 的**节流单行摘要**（每 5 s 最多一行）。
 *  为什么需要：本版日志量大（themis/Unity 刷屏 + logd 限流），关键节点行经常被挤掉，
 *  只能靠「gate=… anyOn=… neutral=… api=…」这一行判定它卡在哪一步。 */
static long long NowMonoMs();          // 定义在 §6.5
static long long NowMonoMsFwd() { return NowMonoMs(); }
static void SyncTrace(const char* why) {
    static std::atomic<long long> lastMs{0};
    const long long now = NowMonoMsFwd();
    long long prev = lastMs.load(std::memory_order_relaxed);
    if (now - prev < 5000) return;
    if (!lastMs.compare_exchange_strong(prev, now, std::memory_order_relaxed)) return;
    LOGI(TPL_LOG " sync@%s anyOn=%d passDone=%d installed=%d neutral=%d exitGuard=%d libReady=%d",
         why, (int)AnyFeatureOn(), (int)g_installPassDone.load(), g_installedCount.load(),
         (int)(g_watchdogFrozen.load() || g_exitGuardMode.load() >= 3),
         g_exitGuardMode.load(), (int)g_libReady.load());
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!AnyFeatureOn()) { SyncTrace("anyOff"); return; }   // 全关：不装、也不卸载
    if (g_installPassDone.load()) return;               // 快路径：一次装钩已完成，不再重跑
    if (!HookInstallTimeReached()) { SyncTrace("delay"); return; }   // ★r20：推迟到启动后 N ms

    std::lock_guard<std::mutex> lk(g_installMutex);     // ★ 串行化，防并发双挂
    if (g_installPassDone.load()) return;               // double-check
    if (!HookInstallTimeReached()) return;

    // ★r20 闸门：看门狗没中和就**不许装钩**（带着活看门狗装钩 = 必然被 exit）。下一 tick 再试。
    // ★r20b 换序：中和优先走「**拒绝出生**」（§⑦.6g，纯 libc 侧、**不写 themis 任何代码页**）；
    //   只有在拒绝没生效（闸未装 / themis 线程早于闸诞生）时才退回 r20 的「冻结」（往 themis .text 写）。
    //   依据：① 分级实测 L5「只改 libc 不触发校验」⇒ libc 是我们唯一验证过的安全面；② L9 已证触发源是
    //   「写代码页这一事件本身」⇒ 冻结动作与触发动作**同类**，这正是它「改写成功却仍退出」的最自洽解释。
    //   ★r20b 关键补充：**只要操作者选了拒绝路径（`nhsy2_nothread≠0`），就绝不退回「冻结」**
    //   —— 否则 SyncHooks 会在 themis 还没装载时就先往它 .text 写（把要验证的变量污染掉），
    //   整个「拒绝出生」实验就永远测不出结论。宁可不装钩（每 tick 重试、日志会喊），也不写 themis 代码页。
    if (!ThemisWatchdogNeutralized()) {
        if (g_ntMode.load() == 0 && FreezeThemisWatchdog()) {
            /* 冻结路径成功 ⇒ 放行（保持 r20 行为） */
        } else {
            static std::atomic<int> n{0};
            if (n.fetch_add(1) < 12) {
                LOGW(TPL_LOG " 看门狗尚未中和（mode=%d 已拒绝=%d）⇒ 本轮暂缓装钩，稍后重试",
                     g_ntMode.load(), g_tcRefused.load());
            }
            SyncTrace("neutralGate");
            return;
        }
    }
    // ★r24 防闪退：解析与装钩两步在**同一个函数帧内**纳入保护区。
    //   之所以不把整个 SyncHooks 包起来：它持有 std::lock_guard，siglongjmp 会跳过 C++ 析构
    //   ⇒ g_installMutex 永久上锁、Tick 线程死锁。包在这两步之内，锁的生命周期不受影响。
    //   解析失败/装钩中崩 ⇒ **不置 pass-done**，下一拍重试（宁可不装，也不让进程陪葬）。
    const bool okResolve = GuardedVoid("resolve.offsets", [&]{ ResolveOffsetsAndEnums(); });
    if (!okResolve) {
        static std::atomic<int> nr{0};
        if (nr.fetch_add(1) < 10) LOGW(TPL_LOG " 偏移/枚举解析崩溃已拦下 ⇒ 本轮不装钩，稍后重试");
        return;
    }
    int installed = 0;
    const bool okInstall = GuardedOr<bool>("install.hooks", false, [&]{ installed = InstallAllHooks(); return true; });
    g_installedCount.store(installed);
    ClearSoftDirty("after-install-hooks");               // ★r20 装钩后立刻清脏位
    if (!(SafeMask() & 4)) ReProtectExecPages("after-install-hooks");   // ★r27：mask=4 时禁用（风暴根因）
    if (!okInstall) {
        static std::atomic<int> ni{0};
        if (ni.fetch_add(1) < 10) LOGW(TPL_LOG " 装钩过程崩溃已拦下（已装 %d 槽）⇒ 不置 pass-done，稍后重试", installed);
        return;
    }
    g_installPassDone.store(true);
}

// ============================================================================
//  ⑦.6 async_safe 日志护盾（进程级；2026-10-11 真机「打着打着闪退」修复）
//
//  ★ 真机铁证（tombstone，10-11 03:51:15 pid 31119 / tid 31203 UnityMain）：
//      #00 libc.so abort+160
//      #01 libc.so __assert+36
//      #02 libc.so void out_vformat<BufferOutputStream>(…)+3248   (= 内联在 async_safe_format_buffer 里)
//      #03 <anonymous:7480000000>（假帧：0x7480000000 段是 rw- IL2CPP 堆，非可执行）
//      Abort message: 'bionic/libc/async_safe/async_safe_log.cpp:424:
//                      assertion "conversion specifier unsupported" failed'
//    ⇒ libc 的 async_safe 格式化器一旦收到**它不认识的 `%` 转换**就直接 assert→abort，
//      也就是「谁传了坏格式串，谁就能把整个游戏进程带走」。崩溃前 1.2 s 是进房间
//      （`Unity: Entering room P012_AGE(Clone)0`），同时用户在点悬浮窗。
//
//  ★ 为什么不能「挂 __assert/__assert2 后 return」：反汇编真机 libc（BuildId
//      f0468d2d3a31c553a7103b6114f35dc6）证实 out_vformat 的 default 分支
//      `0x8532c bl __assert@plt` 之后**紧邻的 0x85330 就是 async_safe_format_buffer 的函数入口**
//      （paciasp; sub sp,sp,#0x130）——编译器把 __assert 当 noreturn，其后没有任何 fallthrough
//      指令；从 __assert 返回 = 踩进下一个函数的序言 ⇒ 必崩。所以只能从「源头」下手。
//
//  ★ 做法：把 libc 内部、**不导出**的 `async_safe_format_buffer(char* buf, size_t, const char* fmt, ...)`
//      （libc.so +0x85330）换成我们自己的实现：
//        · 安装前双指纹：`__assert2`（导出）必须 == base+0x8a128，且目标首两条指令必须是
//          paciasp / sub sp,sp,#0x130；任一不符只 WARN 跳过（fail-soft，跨 libc 版本自动失效而不是挂错）。
//        · 我们的实现**从不调用原函数**（原函数遇坏格式串就 abort），一律 `vsnprintf(buf,size,fmt,ap)`
//          ——libc 公共符号、支持全套转换符、永不 assert；遇到 async_safe 不认/危险的转换
//          （`%n` 会写内存、`%m` 是 glibc 专有、末位孤立 `%`、未知字母）先把该 `%` 转义成 `%%`，
//          于是「坏格式串」最多变成一行丑日志，进程照常活着。
//        · 前 8 次命中打诊断：caller 地址 + dladdr 模块&偏移 + `_Unwind_Backtrace` 5 帧 + 格式串前 160 字符
//          ⇒ 这一行日志直接指出「谁在喂坏格式串」（本轮 tombstone 拿不到的 frame #03）。
//        · thread_local 重入计数：我们自己打日志时若又走到这里，只做最朴素的 vsnprintf、不再打日志。
//
//  ★ 为什么不删：这是**进程级**闸门，与开关无关（和 §④ fatal guard 同级）。删掉它，
//      任何一处上游坏格式串都会立刻恢复「打着打着闪退」。
// ============================================================================
typedef int (*AsfFormatFn)(char* buf, size_t size, const char* fmt, ...);

static AsfFormatFn       g_asfOrig = nullptr;          // 保留仅用于日志/取证
static std::atomic<bool> g_asfShieldArmed{false};
static std::atomic<int>  g_asfBadHits{0};
static thread_local int  t_asfDepth = 0;

// bionic async_safe 支持的转换字母（其余会 assert；`n`/`m` 另有内存写风险）
static inline bool AsfConvKnown(char c) {
    return c == '%' || std::strchr("diouxXeEfFgGaAcsp", c) != nullptr;
}

// 解析一个 `%`（p 指向 '%' 之后首字符）⇒ 返回 specifier 结束位置；*bad 标记「不支持/危险」
static const char* AsfScanSpec(const char* p, bool* bad) {
    while (*p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0' || *p == '\'') ++p;
    if (*p == '*') { ++p; } else { while (*p >= '0' && *p <= '9') ++p; }
    if (*p == '.') {
        ++p;
        if (*p == '*') { ++p; } else { while (*p >= '0' && *p <= '9') ++p; }
    }
    if (p[0] == 'h' && p[1] == 'h') { p += 2; }
    else if (p[0] == 'l' && p[1] == 'l') { p += 2; }
    else if (*p == 'h' || *p == 'l' || *p == 'j' || *p == 'z' || *p == 't' || *p == 'L' || *p == 'q') { ++p; }

    if (*p == '\0') { *bad = true; return p; }      // 末尾孤立 % 同样会 abort
    *bad = !AsfConvKnown(*p);
    return p + 1;
}

// 坏转换 ⇒ 转义成 `%%` + 原样 specifier 正文（`%X` → 输出字面 `%X`）
static bool AsfSanitize(const char* fmt, char* out, size_t outSize) {
    size_t o = 0;
    bool changed = false;
    const char* p = fmt;
    while (*p != '\0' && o + 2 < outSize) {
        if (*p != '%') { out[o++] = *p++; continue; }
        bool bad = false;
        const char* end = AsfScanSpec(p + 1, &bad);
        if (!bad) {
            while (p < end && o + 2 < outSize) out[o++] = *p++;
            continue;
        }
        changed = true;
        out[o++] = '%';
        out[o++] = '%';
        const char* q = p + 1;
        while (q < end && o + 1 < outSize) out[o++] = *q++;
        p = end;
    }
    out[o] = '\0';
    return changed;
}

struct AsfBacktrace {
    char text[300];
    int  len;
};

static _Unwind_Reason_Code AsfBtStep(struct _Unwind_Context* ctx, void* arg) {
    AsfBacktrace* bt = reinterpret_cast<AsfBacktrace*>(arg);
    uintptr_t pc = (uintptr_t)_Unwind_GetIP(ctx);
    if (pc != 0) {
        Dl_info di;
        std::memset(&di, 0, sizeof(di));
        const char* name = "?";
        size_t off = 0;
        if (dladdr(reinterpret_cast<void*>(pc), &di) && di.dli_fname) {
            name = di.dli_fname;
            off  = pc - (uintptr_t)di.dli_fbase;
        }
        const char* slash = std::strrchr(name, '/');
        if (slash) name = slash + 1;
        char one[72];
        int k = std::snprintf(one, sizeof(one), " %s+0x%zx", name, off);
        if (k > 0 && bt->len + k < (int)sizeof(bt->text) - 1) {
            std::memcpy(bt->text + bt->len, one, (size_t)k);
            bt->len += k;
            bt->text[bt->len] = '\0';
        }
    }
    return bt->len >= 240 ? _URC_END_OF_STACK : _URC_NO_REASON;
}

// 只用字面量格式串打日志（铁律：绝不给 logcat 喂动态格式串）
static void AsfReport(int hits, void* caller, const char* fmt) {
    char safe[192];
    size_t i = 0;
    for (const char* p = fmt; *p != '\0' && i + 1 < sizeof(safe); ++p) {
        char c = *p;
        safe[i++] = (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    }
    safe[i] = '\0';

    Dl_info di;
    std::memset(&di, 0, sizeof(di));
    const char* mod = "?";
    size_t off = 0;
    if (caller != nullptr && dladdr(caller, &di) && di.dli_fname) {
        mod = di.dli_fname;
        off = (uintptr_t)caller - (uintptr_t)di.dli_fbase;
    }
    const char* slash = std::strrchr(mod, '/');
    if (slash) mod = slash + 1;

    AsfBacktrace bt;
    bt.len    = 0;
    bt.text[0] = '\0';
    _Unwind_Backtrace(AsfBtStep, &bt);

    LOGW(TPL_LOG " async_safe 护盾 #%d：日志格式串含不支持的转换 ⇒ 已转义、不 abort；caller=%p %s+0x%zx fmt=\"%s\" bt:%s",
         hits, caller, mod, off, safe, bt.text);
}

static int Hooked_AsfFormatBuffer(char* buf, size_t size, const char* fmt, ...) {
    if (t_asfDepth > 0) {                        // 递归/信号上下文：朴素路径，不打任何日志
        if (buf == nullptr || size == 0 || fmt == nullptr) { if (buf && size) buf[0] = '\0'; return 0; }
        va_list ap;
        va_start(ap, fmt);
        int r = vsnprintf(buf, size, fmt, ap);
        va_end(ap);
        return r;
    }
    if (buf == nullptr || size == 0 || fmt == nullptr) { if (buf && size) buf[0] = '\0'; return 0; }

    t_asfDepth = 1;
    char local[1024];
    const char* use = fmt;
    bool changed = false;
    if (std::strchr(fmt, '%') != nullptr && std::strlen(fmt) < sizeof(local)) {
        changed = AsfSanitize(fmt, local, sizeof(local));
        use = local;
    }
    if (changed) {
        int n = g_asfBadHits.fetch_add(1) + 1;
        if (n <= 8) AsfReport(n, __builtin_return_address(0), fmt);
    }
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, size, use, ap);
    va_end(ap);
    t_asfDepth = 0;
    return r;
}

// ---- 装配：双指纹校验后替换 libc 内部函数（fail-soft）----
static void InstallLogAbortShield() {
    if (g_asfShieldArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);        // ★ 与装钩共用互斥，防并发改写 libc
    if (g_asfShieldArmed.load()) return;

    uintptr_t base = getLibraryAddress("libc.so");
    if (base == 0) {
        LOGW(TPL_LOG " async_safe 护盾：libc 基址不可得 ⇒ 跳过（fail-soft）");
        return;
    }
    const uintptr_t kAssert2Off = 0x8a128;   // 指纹 1：同一 build 的导出符号 __assert2
    const uintptr_t kAsfOff     = 0x85330;   // 指纹 2：async_safe_format_buffer（非 dynsym）
    void* assert2 = getSymAddress("libc.so", "__assert2", false);
    if (assert2 == nullptr || reinterpret_cast<uintptr_t>(assert2) != base + kAssert2Off) {
        LOGW(TPL_LOG " async_safe 护盾：libc 布局指纹不符（__assert2=%p 期望=%p）⇒ 跳过",
             assert2, reinterpret_cast<void*>(base + kAssert2Off));
        return;
    }
    void* target = reinterpret_cast<void*>(base + kAsfOff);
    uint32_t w0 = 0, w1 = 0;
    if (!ReadU32Guarded("asf.pro0", target, &w0) ||
        !ReadU32Guarded("asf.pro4", reinterpret_cast<const char*>(target) + 4, &w1)) {
        return;
    }
    if (w0 != 0xd503233Fu || w1 != 0xd104c3FFu) {          // paciasp ; sub sp,sp,#0x130
        LOGW(TPL_LOG " async_safe 护盾：目标序言 %08X %08X 非预期 ⇒ 跳过（fail-soft）", w0, w1);
        return;
    }
    if (!DobbyHookGuarded("asf.shield", target, reinterpret_cast<void*>(Hooked_AsfFormatBuffer),
                          reinterpret_cast<void**>(&g_asfOrig))) {
        return;
    }
    g_asfShieldArmed.store(true);
    LOGI(TPL_LOG " async_safe 日志护盾已装：libc+0x%zX orig=%p（conversion specifier unsupported 不再 abort 进程）",
         (size_t)kAsfOff, reinterpret_cast<void*>(g_asfOrig));

    // ★ 自检（每次启动一次，日志即证据）：故意喂一个坏格式串给**已装护盾**的入口，
    //   若护盾生效 ⇒ 只打一条诊断、返回，不 abort；若没生效 ⇒ 这里会直接闪退（= 护盾没装上）。
    //   注意：只能调 target（已改写成我们实现的入口），绝不能调 g_asfOrig（那是原函数，必 abort）。
    char probe[80];
    probe[0] = '\0';
    int pr = reinterpret_cast<AsfFormatFn>(target)(probe, sizeof(probe), "shield selftest %q end");
    LOGI(TPL_LOG " async_safe 护盾自检：坏格式串已拦下 rc=%d out=\"%s\"（本行之后进程应照常运行）", pr, probe);
}

// ============================================================================
/* ---- ⑦.6c ★r20：exit / _exit 拦截（libc 代码补丁安全：分级 L5 实测只改 libc 不触发 il2cpp 校验）----
 *  背景：2026-10-15 底包（vc603）新增 **libil2cpp 代码完整性校验** —— 改任何一个 il2cpp 方法
 *  的代码，进程约 4 s 后**干净退出** exit(0)（无 tombstone、无 FATAL EXCEPTION）。分级实测：
 *    L0/L3/L4（零补丁）存活 · L5（只改 libc 的 async_safe）存活 · L6（+3 个登录补丁）退出 ·
 *    L7（+65 个功能钩）退出 · **L8（只挂 1 个与启动无关的 Hearts.DeductHP）也退出**
 *  ⇒ 是**全局定时校验**，不是「钩坏了启动路径」。
 *  处置：校验命中的外部表现就是 `exit(0)`/`_exit(0)`。libc 补丁不触发它 ⇒ 把退出吞掉、让进程
 *  继续跑；每次调用都留日志（前 5 次），`setprop debug.starry.nhsy2_block_exit 0` 可放行。 */
static void (*g_exitOrig)(int)  = nullptr;
static void (*g_uexitOrig)(int) = nullptr;
static std::atomic<int>  g_exitSeen{0};
static std::atomic<bool> g_exitShieldArmed{false};

static bool BlockExitEnabled() {
    static std::atomic<int> cached{-1};
    int v = cached.load();
    if (v >= 0) return v == 1;
    char buf[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.nhsy2_block_exit", buf);
    v = (n > 0) ? atoi(buf) : 1;
    cached.store(v);
    return v == 1;
}
static void Hooked_Exit(int code) {
    const int n = g_exitSeen.fetch_add(1) + 1;
    if (BlockExitEnabled() && code == 0) {
        if (n <= 5) LOGW(TPL_LOG " exit(0) 已拦截（第 %d 次）—— 疑似 libil2cpp 完整性校验命中的退出；放行用 setprop debug.starry.nhsy2_block_exit 0", n);
        return;                                   // ★ 吞掉：让进程继续运行
    }
    if (n <= 5) LOGW(TPL_LOG " exit(%d) 放行（第 %d 次）", code, n);
    if (g_exitOrig) g_exitOrig(code);
}
static void Hooked_UExit(int code) {
    const int n = g_exitSeen.fetch_add(1) + 1;
    if (BlockExitEnabled() && code == 0) {
        if (n <= 5) LOGW(TPL_LOG " _exit(0) 已拦截（第 %d 次）—— 同上", n);
        return;
    }
    if (n <= 5) LOGW(TPL_LOG " _exit(%d) 放行（第 %d 次）", code, n);
    if (g_uexitOrig) g_uexitOrig(code);
}
static void InstallExitShield() {
    if (g_exitShieldArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_exitShieldArmed.load()) return;
    g_exitShieldArmed.store(true);
    void* pe = getSymAddress("libc.so", "exit", false);
    void* pu = getSymAddress("libc.so", "_exit", false);
    if (pe && DobbyHookGuarded("exit.shield", pe, reinterpret_cast<void*>(Hooked_Exit),
                               reinterpret_cast<void**>(&g_exitOrig))) {
        LOGI(TPL_LOG " exit 护盾已装：orig=%p（code==0 时拦截）", reinterpret_cast<void*>(g_exitOrig));
    }
    if (pu && DobbyHookGuarded("uexit.shield", pu, reinterpret_cast<void*>(Hooked_UExit),
                               reinterpret_cast<void**>(&g_uexitOrig))) {
        LOGI(TPL_LOG " _exit 护盾已装：orig=%p（code==0 时拦截）", reinterpret_cast<void*>(g_uexitOrig));
    }
}

/* ---- ⑦.6d ★r20：libil2cpp 完整性校验的**钓取与中和**（走 libc 补丁，安全）----
 *  线索：`libthemis.so`（TapTap themis lite 的 JNI 库）导入表含 `memcmp / open / __open_2 /
 *  read / lseek / mprotect / pthread_create / pthread_cond_timedwait` —— 正是「起一个定时线程、
 *  按段读取原始 libil2cpp.so、与内存里的映射逐段 memcmp」的配方；而分级实测已证明
 *  **改 libc 代码不触发该校验**（L5 存活）⇒ 用 libc 补丁去钓它最划算。
 *  做法：挂 `memcmp`；只对「单次比较 ≥ 4 KB」（文件 vs 内存的块比较特征）记账，把**调用者返回地址**
 *  打出来 —— 若落在 libthemis 的映射里，就拿到了校验函数的位置。并可选（`debug.starry.nhsy2_memcmp_spoof=1`）
 *  对「调用者属于 themis」的大块比较**直接返回 0（视为一致）**，从而让校验永远通过、不必改 themis 代码。 */
static int (*g_memcmpOrig)(const void*, const void*, size_t) = nullptr;
static std::atomic<int>      g_mcSeen{0};
static std::atomic<uintptr_t> g_themisBase{0};
static std::atomic<bool>     g_mcProbeArmed{false};

static bool MemcmpSpoofEnabled() {
    static std::atomic<int> cached{-1};
    int v = cached.load();
    if (v >= 0) return v == 1;
    char buf[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.nhsy2_memcmp_spoof", buf);
    v = (n > 0) ? atoi(buf) : 0;
    cached.store(v);
    return v == 1;
}
static int Hooked_Memcmp(const void* a, const void* b, size_t n) {
    if (n >= 256) {
        const uintptr_t lr = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
        /* 记账去重：同一 (n,a,b,lr) 只记一次，避免周期性校验把日志刷满。
         * 热路径 ⇒ try_lock：抢不到锁就直接放行（只影响记账，不影响功能）。 */
        struct Rec { size_t n; uintptr_t a, b, lr; };
        static Rec recs[48];
        static std::atomic<int> nrec{0};
        static std::mutex m;
        std::unique_lock<std::mutex> lk(m, std::try_to_lock);
        if (lk.owns_lock()) {
            const int cnt = nrec.load();
            bool dup = false;
            for (int i = 0; i < cnt && i < 48; i++) {
                if (recs[i].n == n && recs[i].a == (uintptr_t)a && recs[i].b == (uintptr_t)b &&
                    recs[i].lr == lr) { dup = true; break; }
            }
            if (!dup && cnt < 48) {
                recs[cnt] = Rec{n, (uintptr_t)a, (uintptr_t)b, lr};
                nrec.store(cnt + 1);
                LOGW(TPL_LOG " memcmp u#%d n=%zu a=%p b=%p lr=%p", cnt + 1, n, a, b,
                     reinterpret_cast<void*>(lr));
            }
        }
    }
    return g_memcmpOrig ? g_memcmpOrig(a, b, n) : 0;
}

/* 进程内打印**全量** maps（一次性）：消除跨进程 ASLR 歧义，让 a/b/lr 都能落到具体映射上。 */
static void LogKeyModuleBases() {
    FILE* f = fopen("/proc/self/maps", "re");
    if (!f) return;
    char line[512];
    int n = 0;
    while (fgets(line, sizeof(line), f) && n < 40) {
        if (!strstr(line, "libthemis") && !strstr(line, "libil2cpp.so") &&
            !strstr(line, "libunity.so") && !strstr(line, "libc.so") &&
            !strstr(line, "libstarry")) continue;
        char* nl = strchr(line, '\n'); if (nl) *nl = '\0';
        LOGW(TPL_LOG " MAP %s", line);
        n++;
    }
    fclose(f);
    LOGW(TPL_LOG " MAP end(%d)", n);
}

/* 文件侧探针：若校验是「重读原 libil2cpp.so 再比对」，这两条会直接给出**调用者地址**。
 *  themis 导入的是 `__open_2` / `__openat_2`（非变参版本），正好可以安全挂钩。 */
static int  (*g_open2Orig)(const char*, int) = nullptr;
static int  (*g_openat2Orig)(int, const char*, int) = nullptr;
static std::atomic<int> g_openSeen{0};
static int Hooked_Open2(const char* path, int flags) {
    const int k = g_openSeen.fetch_add(1) + 1;
    if (k <= 60) {
        LOGW(TPL_LOG " open#%d path=%s lr=%p", k, path ? path : "(null)",
             __builtin_return_address(0));
    }
    return g_open2Orig ? g_open2Orig(path, flags) : -1;
}
static int Hooked_Openat2(int dirfd, const char* path, int flags) {
    const int k = g_openSeen.fetch_add(1) + 1;
    if (k <= 60) {
        LOGW(TPL_LOG " openat#%d dirfd=%d path=%s lr=%p", k, dirfd, path ? path : "(null)",
             __builtin_return_address(0));
    }
    return g_openat2Orig ? g_openat2Orig(dirfd, path, flags) : -1;
}

/* ★r20 soft-dirty 清除器（决定性假设）：
 *  L9 判决实验里 `CodePatchU32` 已换成**裸 svc** 完全绕开 libc，仍被判退 ⇒ 观测点在**内核/页级**。
 *  最自洽的解释是 themis 用 **soft-dirty 位**做「写检测」：定期 `echo 4 >/proc/self/clear_refs`
 *  复位全进程脏位，再读 `/proc/self/pagemap` 看自己模块的页面有没有被写过 —— 这解释了
 *  ①写回同值也退（只看"写过"不看内容）②约 4 s 的固定延迟（扫描周期）③改 libc 不触发（只扫自己的模块）。
 *  对策：**我们写完立刻把全进程 soft-dirty 清掉**，并起一个轻量线程周期性清（400 ms），
 *  让它的扫描看不到「我们的页面被写过」。 */
static void ClearSoftDirty(const char* why) {
    const int fd = open("/proc/self/clear_refs", O_WRONLY);
    if (fd < 0) { LOGW(TPL_LOG " clear_refs 打不开 errno=%d（why=%s）", errno, why); return; }
    const ssize_t w = write(fd, "4", 1);
    close(fd);
    static std::atomic<int> n{0};
    const int k = n.fetch_add(1) + 1;
    if (k <= 6) LOGW(TPL_LOG " clear_refs(4) #%d why=%s w=%zd", k, why, w);
}

/* ★r20 关键实验：绕开 libc 的 `mprotect`（裸 `svc #0`），并把自己发起的 mprotect 从 themis 眼前藏掉。
 *  依据（2026-10-17 L9 判决实验）：唯一一次代码页改动是「按原值写回」，且 `CodePatchU32` 写完**已把
 *  页权限还原成 R-X、内容零变化**，游戏**照样干净退出** ⇒ 校验盯的不是内容（不是校验和），而是
 *  **mprotect/写页这个事件本身**；而只改 libc（L5）不触发 ⇒ themis 极可能是在 libc 层拦 `mprotect`
 *  来观察「谁把它保护的代码页改成可写」。
 *  做法：① `SvcMprotect()` 用 arm64 系统调用号 226 直接发 svc；② 钩住 libc `mprotect`，凡请求里带
 *  PROT_WRITE 的**都由我们自己发裸 syscall 并直接返回、不向下转发** ⇒ themis 的观察层看不到这次
 *  「代码页变可写」。行为上与真实 mprotect 等价（同一个系统调用），只是不让它记账。 */
static int SvcMprotect(void* addr, size_t len, int prot) {
#if defined(__aarch64__)
    register long x0 __asm__("x0") = reinterpret_cast<long>(addr);
    register long x1 __asm__("x1") = static_cast<long>(len);
    register long x2 __asm__("x2") = static_cast<long>(prot);
    register long x8 __asm__("x8") = 226;   // __NR_mprotect (arm64)
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory", "cc");
    if (x0 < 0) { errno = static_cast<int>(-x0); return -1; }
    return static_cast<int>(x0);
#else
    return mprotect(addr, len, prot);
#endif
}
static int (*g_mprotectLibcOrig)(void*, size_t, int) = nullptr;
static std::atomic<int> g_mphSeen{0};
static std::atomic<bool> g_mprotectHideArmed{false};
static int Hooked_MprotectHide(void* addr, size_t len, int prot) {
    const int k = g_mphSeen.fetch_add(1) + 1;
    if (k <= 40) {
        LOGW(TPL_LOG " mprotect(hide)#%d addr=%p len=%zu prot=%d lr=%p -> 裸 svc", k, addr, len, prot,
             __builtin_return_address(0));
    }
    if (prot & PROT_WRITE) return SvcMprotect(addr, len, prot);   // ★ 不转发：themis 看不到
    if (g_mprotectLibcOrig) return g_mprotectLibcOrig(addr, len, prot);
    return SvcMprotect(addr, len, prot);
}
static void InstallMprotectHider() {
    if (g_mprotectHideArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_mprotectHideArmed.load()) return;
    g_mprotectHideArmed.store(true);
    void* pm = getSymAddress("libc.so", "mprotect", false);
    if (!pm) { LOGW(TPL_LOG " mprotect 隐藏器：符号不可得 ⇒ 跳过"); return; }
    if (DobbyHookGuarded("mprotect.hide", pm, reinterpret_cast<void*>(Hooked_MprotectHide),
                         reinterpret_cast<void**>(&g_mprotectLibcOrig))) {
        LOGI(TPL_LOG " mprotect 隐藏器已装：orig=%p（PROT_WRITE 请求走裸 svc #226，不转发）",
             reinterpret_cast<void*>(g_mprotectLibcOrig));
    }
}

/* ★r20 关键修复尝试：把「可写的代码页」强制改回 RX。
 *  线索：themis 在 `_INIT_0` 里 `pthread_mutex_init` + `pthread_cond_init` 之后起了一个**常驻看门狗线程**
 *  （入口 FUN_001bf3f8，libthemis 0x1bf3f8；代码做了地址基址混淆，静态追到底困难），周期约 4 s。
 *  已排除「内容比对」（同值写也退）。最省事、最自洽的余下解释：它**周期性读 /proc/self/maps**，看
 *  自己模块里有没有出现「可写又可执行」的页 —— Dobby 装钩后常把代码页留在 RWX。
 *  对策：装钩后（并每 500 ms 复查一次）把 libil2cpp/libunity 里所有 rwx 页用裸 svc 强制改回 R-X。 */
static std::atomic<int> g_reprotectRuns{0};
static void ReProtectExecPages(const char* why) {
    FILE* f = fopen("/proc/self/maps", "re");
    if (!f) return;
    char line[512];
    int fixed = 0, seen = 0;
    while (fgets(line, sizeof(line), f)) {
        /* ★r20 扩展：不只模块内，**匿名 RWX 页**（Dobby 跳板页）同样归一化 —— 若看门狗统计的是
         * 「进程里可写可执行的页」，那它一样会看见 Dobby 的匿名跳板。 */
        const bool inModule = strstr(line, "libil2cpp.so") || strstr(line, "libunity.so") ||
                              strstr(line, "libthemis.so");
        const bool anon = (strchr(line, '/') == nullptr);
        if (!inModule && !anon) continue;
        unsigned long s = 0, e = 0; char perms[8] = {0};
        if (sscanf(line, "%lx-%lx %7s", &s, &e, perms) != 3) continue;
        if (!strchr(perms, 'w') || !strchr(perms, 'x')) continue;
        seen++;
        if (SvcMprotect(reinterpret_cast<void*>(s), static_cast<size_t>(e - s),
                        PROT_READ | PROT_EXEC) == 0) {
            fixed++;
            LOGW(TPL_LOG " reprotect(%s): %lx-%lx %s -> R-X", why, s, e, perms);
        } else {
            LOGW(TPL_LOG " reprotect(%s): %lx-%lx %s 改 RX 失败 errno=%d", why, s, e, perms, errno);
        }
    }
    fclose(f);
    const int k = g_reprotectRuns.fetch_add(1) + 1;
    if (k <= 8 || fixed) LOGW(TPL_LOG " reprotect #%d why=%s 发现 rwx=%d 已改=%d", k, why, seen, fixed);
}
static void FlushUncaughtFaultRecords();   // ★r24 前置声明（定义在 GuardThread 之后）
static void* GuardThread(void*) {
    for (;;) {
        usleep(500 * 1000);
        if (!(SafeMask() & 4)) ReProtectExecPages("tick");   // ★r27 二分：bit2=4 关闭
        FlushThreadRecords("tick");     // ★r20b：线程记账的**打印**放在这里（钩子体内禁止打日志）
        FlushExitGuardRecords("tick");  // ★r20c：exit_group 命中的模块解析与打印也在这里（信号处理器里禁止打日志）
        FlushUncaughtFaultRecords();    // ★r24：保护区外崩溃现场的「模块+偏移」解析（信号处理器里不能 fopen maps）
        RearmFaultGuard();              // ★r24：抢回 SIGSEGV/SIGBUS/SIGILL 链头（themis 后装载会顶掉我们）
    }
    return nullptr;
}
// ★r24：把未捕获崩溃现场解析成 `模块+0x偏移`（和静态反汇编/IG5 的 vaddr 可直接对齐）
static void FlushUncaughtFaultRecords() {
    uint32_t w = g_ucFaultW.load(std::memory_order_acquire);
    uint32_t done = g_ucFaultFlushed.load(std::memory_order_relaxed);
    if (w == done) return;
    if (w - done > 8u) done = w - 8u;          // 环形覆盖：只保留最后 8 条
    while (done != w) {
        const UncaughtFaultRec* r = &g_ucFaults[done & 7u];
        char pc[128], lr[128], sp[128];
        ModOff(r->pc, pc, sizeof(pc));
        ModOff(r->lr, lr, sizeof(lr));
        ModOff(r->sp, sp, sizeof(sp));
        LOGW(TPL_LOG " ★未捕获崩溃定位 #%u sig=%d tid=%d addr=%p pc=%s lr=%s sp=%s",
             done, r->sig, r->tid, (void*)r->addr, pc, lr, sp);
        ++done;
    }
    g_ucFaultFlushed.store(w, std::memory_order_release);
}

static void StartSoftDirtyCleaner() {   // 复用原入口：把「清脏位线程」升级成「页权限守护线程」
    static std::atomic<bool> once{false};
    if (once.exchange(true)) return;
    pthread_t t;
    if (pthread_create(&t, nullptr, GuardThread, nullptr) == 0) {
        pthread_detach(t);
        LOGI(TPL_LOG " 页权限守护线程已起（每 500 ms 把 libil2cpp/libunity 的 rwx 页改回 R-X）");
    } else {
        LOGW(TPL_LOG " 页权限守护线程创建失败");
    }
}

/* ★r20 关键修复：**冻结 themis 看门狗线程**（本轮最终解法）。
 *  定位过程（可复核）：① IG5 静态确认 themis 在 `_INIT_0`（构造函数）里 `pthread_mutex_init` +
 *  `pthread_cond_init` 后起了一个常驻线程（入口 libthemis+0x1bf3f8），是它唯一的周期线程；
 *  ② root 采样 `/proc/<pid>/task/<tid>/syscall` 的 PC，唯一长期停在 **libthemis+0xc16e0** 的线程就是它；
 *  ③ 本地反汇编 0xc16a0-0xc1800 显示 0xc16d8/0xc16dc 正是 `mov w8,#101(nanosleep); svc #0`，
 *  其后 0xc16e0 起是返回点 —— 「睡 N 秒 → 巡检 → 再睡」的循环。
 *  做法：把 0xc16c4（原 `sxtw x8,w8`，机器码 0x93407d08）改成 `movz x8,#0xffff,lsl #16`
 *  （0xD2BFFFE8 ≈ 4294901760 秒 ≈ 136 年）⇒ 看门狗第一次睡下去就再也不醒，之后既不巡检也不会
 *  `exit_group`。补丁前按机器码**指纹校验**，不符就不动（换版本时自动失效而不是改坏）。 */
/* themis 基址取法：**不能走 /proc/self/maps** —— 实测应用侧（同 uid）在自己的 maps 里
 *  **看不到 libthemis.so 的任何行**（themis 隐藏了自身映射；root 从外部 cat 才看得到），
 *  框架的 xdl_open 也因此报 `xdl_open failed for libthemis.so`。
 *  改用系统链接器自己认识已加载库这一点：`dlopen("libthemis.so", RTLD_NOLOAD)` 拿句柄 →
 *  `dlsym(handle,"JNI_OnLoad")` 拿到**模块内地址** → 从该页起**回扫找 ELF 头**（\x7fELF）得基址。 */
static uintptr_t FindThemisBase() {
    void* h = dlopen("libthemis.so", RTLD_NOW | RTLD_NOLOAD);
    if (!h) return 0;
    void* sym = dlsym(h, "JNI_OnLoad");
    dlclose(h);
    if (!sym) return 0;
    uintptr_t a = reinterpret_cast<uintptr_t>(sym) & ~static_cast<uintptr_t>(0xFFF);
    for (int i = 0; i < 0x400; i++, a -= 0x1000) {          // 回扫 ≤4 MB（模块本身 ~850 KB）
        if (memcmp(reinterpret_cast<const void*>(a), "\x7f" "ELF", 4) == 0) return a;
    }
    return 0;
}
static bool FreezeThemisWatchdog() {
    const uintptr_t base = FindThemisBase();
    if (!base) { LOGW(TPL_LOG " 冻结看门狗：找不到 libthemis 基址 ⇒ 稍后重试"); return false; }
    const uint32_t* p = reinterpret_cast<const uint32_t*>(base + 0xc16c4);
    const uint32_t cur = *p;
    LOGW(TPL_LOG " 冻结看门狗：themis 基址=%p 目标机器码=%08x（期望 93407d08）",
         reinterpret_cast<void*>(base), cur);
    if (cur != 0x93407d08u) {
        LOGW(TPL_LOG " 冻结看门狗：指纹不符 ⇒ 不动（该版本可能已改）");
        return false;
    }
    const bool ok = CodePatchU32("watchdog.freeze",
                                 const_cast<uint32_t*>(p), 0xD2BFFFE8u);
    LOGW(TPL_LOG " 冻结看门狗：改写 %s（睡眠改 ≈136 年）", ok ? "成功" : "失败");
    if (ok) g_watchdogFrozen.store(true);
    return ok;
}

/* ==== ⑦.6g ★r20b：看门狗线程「拒绝出生」闸（纯 libc 侧，本轮换的方法）====
 *  为什么不再用 r20 的「冻结」：冻结＝把 themis+0xc16c4 改成 `movz x8,#0xffff,lsl#16`（睡 ≈136 年），
 *    · 它只掐**一个 sleep 点**，而循环里还可能有别的检查点/别的线程（r20 「下一步 1」已怀疑）；
 *    · 更要紧：它**往 themis 自己的 .text 写**，而 L9 判决实验已证触发源是「写代码页这一事件本身」
 *      ⇒ 解决动作与触发动作**同类**。这是「改写成功却仍退出」的最自洽解释，也是本闸要绕开的东西。
 *  本闸做的是「在源头不让巡检线程诞生」：挂 libc `pthread_create`，当 `start_routine` 落在 themis 内
 *    （或等于指定偏移）时**直接 `return 0`（假装成功）而不建线程** ⇒ 一次掐掉该线程的**全部** sleep /
 *    检查点，且**完全不碰 themis 任何代码页**（libc 是分级实测 L5 唯一验证过的安全面）。
 *  仓外同机理依据（已落 `10_docs/_state/外部方案台账.md` §1 X-13）：看雪 thread-289359（libmsaoaidsec.so
 *    型检测线程）＝「Hook pthread_create，识别到来自该 SO 的创建请求就 return 0，反调试线程永不创建」；
 *    看雪 thread-284838 补充：检测方会**核对 `start_routine` 参数地址**，非预期地址会反复重建 ⇒ 拒绝闸
 *    必须能按**偏移**精确打击（故提供 mode 2），不要只会按「来自哪个 so」一刀切。
 *  分两轮，**同一份 so**，第二轮只改 setprop、不重新出包：
 *    round-1（默认 `debug.starry.nhsy2_nothread=0`）⇒ **只记账不拒绝**：先拿到 themis 起了几个线程、
 *      entry 偏移各是多少（日志 `pc#N fn=… arg=… lr=…`、落在 themis 的打成 `**themis+0x…**`）。
 *    round-2 `=1` 拒绝 themis 全部线程；`=0x<偏移>`（如 `0x1bf3f8`）只拒绝该 entry。逃生门 `=-1` 不装闸。
 *  ★ 钩子体纪律（针对 r20「装 libc 探针 ⇒ mod 线程在装钩前死锁」事故，务必保持）：
 *    钩子内**零锁、零日志、零系统调用、零内存分配、零 dladdr/FindThemisBase**（后者会碰链接器锁）。
 *    记账只写定长数组（写完再以 release 发布序号），**打印一律留给我方守护线程** FlushThreadRecords()。 */
static constexpr int kTcRecMax = 1024;      // ★r20b：64 太小 —— 实测 themis 装载后 10 s 就爆表（第 65 次创建）
static constexpr int kTcUniqMax = 128;      // 只打印「首次出现的 (fn,lr)」，避免 1024 条刷屏
static constexpr uintptr_t kVaMask = 0x0000FFFFFFFFFFFFull;   // 去掉 PAC 签名（高 16 位）
struct TcRec { uintptr_t fn, arg, lr; };
static TcRec g_tcRec[kTcRecMax];
static std::atomic<uint32_t> g_tcSeq[kTcRecMax];      // 0=未就绪；n=第 n 条已写完（release 发布）
static std::atomic<uint32_t> g_tcN{0};                // 已观测到的线程创建总次数（可 > kTcRecMax）
static std::atomic<uint32_t> g_tcFlushed{0};
static std::atomic<int>      g_ntOff{0};              // mode 2 的目标 entry 偏移
static std::atomic<bool>     g_pcGateArmed{false};
static std::atomic<uintptr_t> g_themisHi{0};          // themis 上界（ELF phdr 实算）
static int (*g_pcGateOrig)(void*, const void*, void* (*)(void*), void*) = nullptr;

static int Hooked_PthreadCreateGate(void* a, const void* attr, void* (*fn)(void*), void* arg) {
    const uint32_t i = g_tcN.fetch_add(1, std::memory_order_relaxed);
    if (i < kTcRecMax) {
        g_tcRec[i].fn  = reinterpret_cast<uintptr_t>(fn);
        g_tcRec[i].arg = reinterpret_cast<uintptr_t>(arg);
        g_tcRec[i].lr  = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
        g_tcSeq[i].store(i + 1, std::memory_order_release);
    }
    const int mode = g_ntMode.load(std::memory_order_relaxed);
    if (mode) {
        const uintptr_t lo = g_themisBase.load(std::memory_order_relaxed);
        const uintptr_t hi = g_themisHi.load(std::memory_order_relaxed);
        /* ★ 必须先去 PAC：实测本机 fn 可能是签名指针（形如 0xab0000xxxxxxxxxx），
         *   原样比较必然落在区间外 ⇒ 拒绝闸静默失效。 */
        const uintptr_t p  = reinterpret_cast<uintptr_t>(fn) & kVaMask;
        if (lo && hi > lo && p >= lo && p < hi) {
            if (mode == 1 || static_cast<int>(p - lo) == g_ntOff.load(std::memory_order_relaxed)) {
                g_tcRefused.fetch_add(1, std::memory_order_relaxed);
                return 0;                            // ★ 假装成功：巡检线程永不诞生
            }
        }
    }
    return g_pcGateOrig ? g_pcGateOrig(a, attr, fn, arg) : -1;
}

/* ELF phdr 实算模块跨度：**只允许在我方线程调用**。拍脑袋的固定窗口（曾用 4 MB）会把邻居模块
 *  算进 themis 区间 ⇒ 拒绝闸可能误伤别的库的线程。此模块实测仅 ~0xD8000，必须按实际来。 */
static uintptr_t ElfSpanEnd(uintptr_t base) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(base);
    if (memcmp(p, "\x7f" "ELF", 4) != 0 || p[4] != 2) return 0;      // 64-bit only
    uint64_t phoff = 0; uint16_t phentsize = 0, phnum = 0;
    memcpy(&phoff, p + 32, 8);
    memcpy(&phentsize, p + 54, 2);
    memcpy(&phnum, p + 56, 2);
    if (!phoff || phentsize < 56 || phnum == 0 || phnum > 64) return 0;
    uintptr_t maxEnd = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        const uint8_t* ph = p + phoff + static_cast<uint64_t>(i) * phentsize;
        uint32_t type = 0; memcpy(&type, ph, 4);
        if (type != 1) continue;                                     // PT_LOAD
        uint64_t vaddr = 0, filesz = 0, memsz = 0;
        memcpy(&vaddr, ph + 16, 8);
        memcpy(&filesz, ph + 32, 8);
        memcpy(&memsz,  ph + 40, 8);
        const uint64_t end = vaddr + (memsz > filesz ? memsz : filesz);
        if (base + end > maxEnd) maxEnd = base + end;
    }
    return maxEnd;
}

/* themis 区间刷新：**只允许在我方线程调用**（含 dlopen/dlsym，会碰链接器锁）。 */
static void RefreshThemisRange() {
    if (g_themisHi.load() > g_themisBase.load()) return;
    const uintptr_t b = FindThemisBase();
    if (!b) return;
    uintptr_t end = ElfSpanEnd(b);
    if (end <= b) end = b + 0x200000;    // 兜底 2 MB（phdr 读失败时）
    g_themisBase.store(b);
    g_themisHi.store(end);
    LOGW(TPL_LOG " themis 区间已定：base=%p hi=%p（跨度 %lu KB，源自 ELF phdr）",
         reinterpret_cast<void*>(b), reinterpret_cast<void*>(end),
         static_cast<unsigned long>((end - b) / 1024));
}

static void FlushThreadRecords(const char* why) {
    const uint32_t n = g_tcN.load(std::memory_order_relaxed);
    const uint32_t f = g_tcFlushed.load(std::memory_order_relaxed);
    static std::atomic<int>  lastRefused{-1};
    static std::atomic<bool> baseLogged{false};
    static std::atomic<bool> ovLogged{false};
    static uintptr_t uniq[kTcUniqMax][2];
    static std::atomic<int> nUniq{0};
    const int rf = g_tcRefused.load(std::memory_order_relaxed);
    const bool newRec = (n > f);
    const bool refChanged = (rf != lastRefused.load());
    if (!newRec && !refChanged) return;
    RefreshThemisRange();
    const uintptr_t lo = g_themisBase.load(std::memory_order_relaxed);
    const uintptr_t hi = g_themisHi.load(std::memory_order_relaxed);
    const uint32_t cap = (n < static_cast<uint32_t>(kTcRecMax)) ? n : static_cast<uint32_t>(kTcRecMax);
    for (uint32_t i = f; i < cap; i++) {
        if (g_tcSeq[i].load(std::memory_order_acquire) != i + 1) break;   // 该条还没写完
        const TcRec& r = g_tcRec[i];
        g_tcFlushed.store(i + 1, std::memory_order_relaxed);              // 先推进游标，防重复打印
        const uintptr_t ufn = r.fn & kVaMask, ulr = r.lr & kVaMask;
        /* 去重：1024 条里绝大多数是同几个 (fn,lr) 的重复（Unity/音频/GC 线程池），只打印首次。 */
        const int nu = nUniq.load();
        bool dup = false;
        for (int k = 0; k < nu && k < kTcUniqMax; k++) {
            if (uniq[k][0] == ufn && uniq[k][1] == ulr) { dup = true; break; }
        }
        if (dup) continue;
        if (nu < kTcUniqMax) { uniq[nu][0] = ufn; uniq[nu][1] = ulr; nUniq.store(nu + 1); }
        if (lo && hi > lo && ufn >= lo && ufn < hi) {
            LOGW(TPL_LOG " %s pc#%u **themis+0x%lx**（疑巡检线程）fn=%p arg=%p lr=%p", why, i + 1,
                 static_cast<unsigned long>(ufn - lo), reinterpret_cast<void*>(ufn),
                 reinterpret_cast<void*>(r.arg), reinterpret_cast<void*>(ulr));
        } else {
            LOGW(TPL_LOG " %s pc#%u fn=%p arg=%p lr=%p（lr 是否在 themis：%s）", why, i + 1,
                 reinterpret_cast<void*>(ufn), reinterpret_cast<void*>(r.arg),
                 reinterpret_cast<void*>(ulr),
                 (lo && hi > lo && ulr >= lo && ulr < hi) ? "是 ★" : "否");
        }
    }
    if (!baseLogged.load() && lo) {
        baseLogged.store(true);
        LOGW(TPL_LOG " %s THEMIS base=%p hi=%p（mode=%d off=+0x%x）", why, reinterpret_cast<void*>(lo),
             reinterpret_cast<void*>(hi), g_ntMode.load(), g_ntOff.load());
    }
    if (refChanged) {
        lastRefused.store(rf);
        LOGW(TPL_LOG " %s 已拒绝出生 themis 线程=%d（mode=%d off=+0x%x 观测创建=%u）",
             why, rf, g_ntMode.load(), g_ntOff.load(), n);
    }
    if (n > static_cast<uint32_t>(kTcRecMax) && !ovLogged.exchange(true)) {
        LOGW(TPL_LOG " %s 线程创建次数 %u 超记账上限 %d ⇒ 只记前 %d 条", why, n, kTcRecMax, kTcRecMax);
    }
}

/* 中和判据：冻结成功，或「拒绝出生」已确实发生过一次（mode≠0 且 refused>0），
 *  ★r20c 或 **exit_group 闸已在「就地停住」档（≥3）** —— 那一档能让任何检查器的裸 svc 退出失效，
 *  所以**不必再往 themis 代码页写**（r20 的冻结法本身就是"写代码页"这件事，是我们要避开的动作面）。
 *  实测依据：mode=3 下 3 个登录补丁 + 真凶线程被停住，进程一路走到 `native menu shown` / `LoginService: SDK Initialized`。 */
static bool ThemisWatchdogNeutralized() {
    if (g_watchdogFrozen.load()) return true;
    if (g_exitGuardMode.load() >= 3) return true;
    return g_ntMode.load() != 0 && g_tcRefused.load() > 0;
}

static void InstallPthreadCreateGate() {
    if (g_pcGateArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_pcGateArmed.load()) return;
    g_pcGateArmed.store(true);
    char buf[PROP_VALUE_MAX] = {0};
    const int n = __system_property_get("debug.starry.nhsy2_nothread", buf);
    /* ★r20c 收官定案：**默认 0xC1240**（只拒 themis 看门狗这一个 entry，不碰别的 themis 线程/业务线程）。 */
    const long v = (n > 0) ? strtol(buf, nullptr, 0) : 0xC1240;
    if (v < 0) { LOGI(TPL_LOG " pthread_create 闸：属性=%ld ⇒ 逃生门生效，不装闸（回到 r20 冻结路径）", v); return; }
    if (v == 1)      g_ntMode.store(1);
    else if (v > 1) { g_ntOff.store(static_cast<int>(v)); g_ntMode.store(2); }
    else             g_ntMode.store(0);
    void* pp = getSymAddress("libc.so", "pthread_create", false);
    if (!pp) { g_ntMode.store(0); LOGW(TPL_LOG " pthread_create 闸：符号不可得 ⇒ 跳过（退化为只靠冻结）"); return; }
    if (DobbyHookGuarded("pthread_create.gate", pp, reinterpret_cast<void*>(Hooked_PthreadCreateGate),
                         reinterpret_cast<void**>(&g_pcGateOrig))) {
        LOGI(TPL_LOG " pthread_create 闸已装：orig=%p mode=%d(0=只记账/1=拒 themis 全部/2=只拒一个) off=+0x%x",
             reinterpret_cast<void*>(g_pcGateOrig), g_ntMode.load(), g_ntOff.load());
    } else {
        g_ntMode.store(0);
        LOGW(TPL_LOG " pthread_create 闸装失败（DobbyHookGuarded=false）⇒ 退化为只记账");
    }
}

/* ==== ⑦.6h ★r20c：`exit_group` 的 seccomp 闸（指名真凶 + 可选就地中和）====
 *  现场（r20b 实测）：任一 libil2cpp 代码页补丁之后 **固定 4.427/4.441/4.440 s** 干净退出；退出**不经 libc**
 *    （`exit`/`_exit` 护盾从未命中）⇒ 凶手用**裸 `svc exit_group`**；且退出时 `libthemis.so` 尚未 dlopen
 *    ⇒ 真凶不是 themis 看门狗（r20 的核心归属已否证）。
 *  裸 svc 在用户态**钩不到**（没有函数可挂），但在**内核边界**可以拦：seccomp 过滤器按 syscall 号命中，
 *    并用 `SECCOMP_FILTER_FLAG_TSYNC` **一次同步到全部现有线程**（此后新建线程自动继承）
 *    ⇒ 不需要知道凶手是哪个线程、也不需要它由谁创建，这正好补上 r20b「按线程找巡检者」失败的那一环。
 *  五档 prop `debug.starry.nhsy2_exitguard`（★r24 起默认 4 = RET_ERRNO(EPERM)，见函数内长注释）：
 *    1 = `SECCOMP_RET_LOG`：只记录。内核把 `syscall=94 … comm=` 写进 audit，而本机 **audit 确实进 logcat**
 *        （实测 `logcat -b events | grep -c audit` = 318，**记录里带 `ip=`**）⇒ 直接**点名凶手线程**（最安全，先跑这一档）。
 *    2 = `SECCOMP_RET_TRAP`：**就地中和**。内核给该线程发 SIGSYS，我在处理器里只做「记 PC + 把 x0 置 -EPERM」
 *        （异步信号安全：只写定长数组，不打日志、不分配），返回后 **exit_group 不执行 ⇒ 进程不退**；
 *        模块+RVA 由守护线程下一拍解析打印。
 *    3 = `SECCOMP_RET_TRAP` + **把该线程就地停住**（pc 改指向 `ParkTrappedThread`）：实测该 syscall 桩页
 *        `svc` 之后是**全零**（AArch64 解成 `udf #0`）⇒ 第 2 档放它继续执行会 SIGILL 崩死；
 *        第 3 档不让它执行桩页后续字节 ⇒ 进程可望**存活**（代价：若该线程持锁则可能拖住别人）。
 *  记录内容（第 2/3 档）：pc（桩页内）+ **lr=x30（调用桩页的返回地址＝真凶本人所在模块+RVA）** + fp + sp + tid + 栈字。
 *  边界：① 只拦 `exit_group`（不碰其它 syscall）；② 第 2/3 档会连**合法退出**一起拦（实验档，默认关）；
 *    ③ 凶手若换成 `tgkill`/`_exit` 等别的路，本闸失效（届时看 audit 里换成了哪个 syscall）。 */

/* 地址 → 「模块名+文件相对偏移（含段权限）」。只在我方线程调用（要 fopen/malloc）。 */
static void ResolvePcToModule(uintptr_t pc, char* out, size_t cap) {
    out[0] = '\0';
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) { snprintf(out, cap, "%p(打不开 maps)", reinterpret_cast<void*>(pc)); return; }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        unsigned long long s = 0, e = 0, off = 0; char perms[8] = {0};
        if (sscanf(line, "%llx-%llx %7s %llx", &s, &e, perms, &off) != 4) continue;
        if (pc < s || pc >= e) continue;
        const char* slash = strrchr(line, '/');
        if (slash) {
            char name[128];
            snprintf(name, sizeof(name), "%s", slash + 1);
            char* nl = strchr(name, '\n'); if (nl) *nl = '\0';
            snprintf(out, cap, "%s+%#llx [段 %s 起 %#llx]", name,
                     static_cast<unsigned long long>(off + (pc - s)), perms, s);
        } else {
            snprintf(out, cap, "[anon]+%#llx [段 %s 起 %#llx]",
                     static_cast<unsigned long long>(pc - s), perms, s);
        }
        break;
    }
    fclose(f);
    if (!out[0]) snprintf(out, cap, "%p(不在任何映射内)", reinterpret_cast<void*>(pc));
}

static constexpr int kEgRecMax = 8;
static constexpr int kEgStackWords = 16;
struct EgRec {
    uintptr_t pc, lr, fp, sp, tid;
    uintptr_t stk[kEgStackWords];
};
static EgRec g_egRec[kEgRecMax];
static std::atomic<uint32_t> g_egSeq[kEgRecMax];
static std::atomic<uint32_t> g_egN{0};
static std::atomic<uint32_t> g_egFlushed{0};
static std::atomic<int> g_egBlocked{0};
static std::atomic<bool> g_exitGuardArmed{false};

/* ★r20c 第 3 档用：被拦下的线程就地处「永久等待」，**绝不执行桩页 svc 之后的字节**
 *  （实测那里的内容是 0 ⇒ AArch64 解成 `udf #0` ⇒ 直接 SIGILL 崩死，这就是第 2 档仍"死"的原因）。
 *  永不返回；故意不加任何同步/日志（在信号处理器里被跳转过来）。 */
static void ParkTrappedThread() {
    for (;;) { __asm__ __volatile__("wfe" ::: "memory"); }
}

/* ★ SIGSYS 处理器：**必须异步信号安全** —— 只写定长数组 + 原子 + 读本线程栈，禁止日志/分配/fopen。
 *  记录 pc（桩页内 svc 之后）、**lr=x30（调用桩页的返回地址＝真凶本人）**、fp=x29、sp、tid（裸 syscall 取）、
 *  以及 sp 上方 16 个栈字（供继续回溯）。sp 之上是本帧已用栈，必定已映射 ⇒ 读取安全。 */
static void OnSigsys(int, siginfo_t*, void* uc_) {
    ucontext_t* uc = reinterpret_cast<ucontext_t*>(uc_);
    const uint32_t i = g_egN.fetch_add(1, std::memory_order_relaxed);
    if (i < kEgRecMax) {
        EgRec& r = g_egRec[i];
        r.pc  = static_cast<uintptr_t>(uc->uc_mcontext.pc);
        r.lr  = static_cast<uintptr_t>(uc->uc_mcontext.regs[30]);
        r.fp  = static_cast<uintptr_t>(uc->uc_mcontext.regs[29]);
        r.sp  = static_cast<uintptr_t>(uc->uc_mcontext.sp);
        r.tid = static_cast<uintptr_t>(syscall(__NR_gettid));
        const uintptr_t* p = reinterpret_cast<const uintptr_t*>(r.sp);
        for (int k = 0; k < kEgStackWords; ++k) r.stk[k] = p[k];
        g_egSeq[i].store(i + 1, std::memory_order_release);
    }
    g_egBlocked.fetch_add(1, std::memory_order_relaxed);
    if (g_exitGuardMode.load(std::memory_order_relaxed) >= 3) {
        uc->uc_mcontext.pc = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&ParkTrappedThread));
        return;                                // 永不到达（ParkTrappedThread 不返回）—— 线程就地停住
    }
    uc->uc_mcontext.regs[0] = static_cast<uint64_t>(-EPERM);   // 第 2 档：让该次 syscall「失败」
}

static void FlushExitGuardRecords(const char* why) {
    const uint32_t n = g_egN.load(std::memory_order_relaxed);
    const uint32_t f = g_egFlushed.load(std::memory_order_relaxed);
    static std::atomic<bool> armedLogged{false};
    if (n == f) {
        if (!armedLogged.load() && g_exitGuardMode.load() != 0 && g_exitGuardArmed.load()) {
            armedLogged.store(true);
            LOGW(TPL_LOG " %s exit_group 闸：mode=%d 已就位，尚未命中", why, g_exitGuardMode.load());
        }
        return;
    }
    const uint32_t cap = (n < static_cast<uint32_t>(kEgRecMax)) ? n : static_cast<uint32_t>(kEgRecMax);
    for (uint32_t i = f; i < cap; i++) {
        if (g_egSeq[i].load(std::memory_order_acquire) != i + 1) break;
        g_egFlushed.store(i + 1, std::memory_order_relaxed);
        const EgRec& r = g_egRec[i];
        char mpc[192] = {0}, mlr[192] = {0}, mfp[192] = {0};
        ResolvePcToModule(r.pc, mpc, sizeof(mpc));
        ResolvePcToModule(r.lr, mlr, sizeof(mlr));
        ResolvePcToModule(r.fp, mfp, sizeof(mfp));
        char comm[64] = {0}, cpath[96];
        snprintf(cpath, sizeof(cpath), "/proc/self/task/%lu/comm", static_cast<unsigned long>(r.tid));
        if (FILE* cf = fopen(cpath, "re")) {
            if (fgets(comm, sizeof(comm), cf)) { char* nl = strchr(comm, '\n'); if (nl) *nl = '\0'; }
            fclose(cf);
        }
        LOGW(TPL_LOG " %s ★exit_group 命中 #%u：tid=%lu comm=\"%s\"（累计拦下=%d mode=%d）", why, i + 1,
             static_cast<unsigned long>(r.tid), comm, g_egBlocked.load(), g_exitGuardMode.load());
        LOGW(TPL_LOG " %s    ★调用者 lr=%p → %s", why, reinterpret_cast<void*>(r.lr), mlr);
        LOGW(TPL_LOG " %s    桩页 pc=%p → %s", why, reinterpret_cast<void*>(r.pc), mpc);
        LOGW(TPL_LOG " %s    fp=%p → %s / sp=%p", why, reinterpret_cast<void*>(r.fp), mfp,
             reinterpret_cast<void*>(r.sp));
        char buf[640]; int off = 0; int shown = 0;
        buf[0] = '\0';
        for (int k = 0; k < kEgStackWords && shown < 6; ++k) {
            const uintptr_t v = r.stk[k];
            if (v < 0x1000) continue;
            char mm[192] = {0};
            ResolvePcToModule(v, mm, sizeof(mm));
            if (strstr(mm, "libc.so") || strstr(mm, "[anon]") || strstr(mm, "不在任何映射")) continue;
            const int w = snprintf(buf + off, sizeof(buf) - static_cast<size_t>(off), " [%d]%s", k, mm);
            if (w <= 0 || off + w >= static_cast<int>(sizeof(buf)) - 8) break;
            off += w; shown++;
        }
        if (shown) LOGW(TPL_LOG " %s    栈上候选返回地址：%s", why, buf);
    }
    if (n > static_cast<uint32_t>(kEgRecMax)) {
        static std::atomic<bool> ov{false};
        if (!ov.exchange(true)) LOGW(TPL_LOG " %s exit_group 命中 %u 次，超记录上限 %d", why, n, kEgRecMax);
    }
}

static void InstallExitGroupGuard() {
    if (g_exitGuardArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_exitGuardArmed.load()) return;
    g_exitGuardArmed.store(true);
    char buf[PROP_VALUE_MAX] = {0};
    const int pn = __system_property_get("debug.starry.nhsy2_exitguard", buf);
    /* ★r20c 收官定案：**默认 3**（不再依赖 setprop）—— 10.15 底包反篡改靠裸 svc `exit_group` 退出，
     *   必须就地停住那个线程功能钩才装得上；用户 2026-10-17 L3 实测（69 钩 + 本档）功能全部有效。prop 仍可覆盖。 */
    /* ★r24（vc646 真机实测，2026-10-25）：**默认改成 4 = RET_ERRNO(EPERM)**。
     *  为什么不再用 3（RET_TRAP + 停住线程）：本版的反篡改 `exit_group` 是**多线程同时**发的
     *  （一次事故里 debuggerd 连开 6+ 个 dumper），RET_TRAP 每命中一次就发一次 SIGSYS，
     *  而我们只在一个线程上把 pc 改到 ParkTrappedThread ⇒ 其余命中仍按致命 SIGSYS 处理，
     *  进程照样死（真机日志：多次 `F DEBUG: signal 31 (SIGSYS), code 1 (SYS_SECCOMP)` 后 `has died`）。
     *  RET_ERRNO 不产生任何信号：内核直接把这次 exit_group 判成 `-EPERM` 返回给调用者，
     *  线程继续跑、不需要信号处理器、也不需要停住谁 ⇒ 多线程同时命中也不会死人。
     *  第 1/2/3 档保留作取证（1=只记账 / 2=TRAP 放行 / 3=TRAP+停住）。 */
    int mode = (pn > 0) ? atoi(buf) : 4;
    if (mode <= 0) { LOGI(TPL_LOG " exit_group 闸：未启用（debug.starry.nhsy2_exitguard=0）"); return; }
    if (mode > 4) mode = 4;
    g_exitGuardMode.store(mode);
    if (mode == 2 || mode == 3) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = OnSigsys;
        sa.sa_flags = SA_SIGINFO | SA_NODEFER;
        sigemptyset(&sa.sa_mask);
        if (sigaction(SIGSYS, &sa, nullptr) != 0) {
            LOGW(TPL_LOG " exit_group 闸：装 SIGSYS 处理器失败 errno=%d（mode=2 将退化为进程被杀）", errno);
        }
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        LOGW(TPL_LOG " exit_group 闸：PR_SET_NO_NEW_PRIVS 失败 errno=%d（继续尝试）", errno);
    }
    const uint32_t action = (mode == 4) ? (SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA))
                            : (mode >= 2) ? SECCOMP_RET_TRAP
                                          : SECCOMP_RET_LOG;
    struct sock_filter f[7];
    f[0] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch));
    f[1] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_AARCH64, 1, 0);
    f[2] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    f[3] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr));
    f[4] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_exit_group, 0, 1);
    f[5] = BPF_STMT(BPF_RET | BPF_K, action);
    f[6] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    struct sock_fprog prog;
    prog.len = static_cast<unsigned short>(sizeof(f) / sizeof(f[0]));
    prog.filter = f;
    errno = 0;
    const long r = syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog);
    if (r != 0) {
        const int e1 = errno;
        errno = 0;
        const long r2 = syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog);
        const int e2 = errno;
        LOGW(TPL_LOG " exit_group 闸：TSYNC rc=%ld errno=%d ⇒ 退回单线程安装 rc=%ld errno=%d（只覆盖本线程）",
             r, e1, r2, e2);
        if (r2 != 0) { g_exitGuardMode.store(0); LOGW(TPL_LOG " exit_group 闸：安装失败 ⇒ 放弃"); return; }
    }
    LOGI(TPL_LOG " exit_group 闸已装：mode=%d（1=RET_LOG 只记账 / 2=RET_TRAP 放行 / 3=RET_TRAP+停住线程 / 4=RET_ERRNO(EPERM) 无信号中和）",
         mode);
}

/* mprotect 探针：Dobby 改码必须先 mprotect 放开写权限；若 themis 靠「页权限/写入」发现篡改，
 * 这里的 lr 会指出是谁在看。同时也能看到 themis 是否自己回改权限。 */
static int (*g_mprotectOrig)(void*, size_t, int) = nullptr;
static std::atomic<int> g_mpSeen{0};
static int Hooked_Mprotect(void* addr, size_t len, int prot) {
    const int k = g_mpSeen.fetch_add(1) + 1;
    if (k <= 40) {
        LOGW(TPL_LOG " mprotect#%d addr=%p len=%zu prot=%d lr=%p", k, addr, len, prot,
             __builtin_return_address(0));
    }
    return g_mprotectOrig ? g_mprotectOrig(addr, len, prot) : -1;
}

static void InstallMemcmpProbe() {
    if (g_mcProbeArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_mcProbeArmed.load()) return;
    g_mcProbeArmed.store(true);
    LogKeyModuleBases();          // 先在进程内留下各模块基址（离线解析 LR 用）
    /* themis 的映射范围：`getLibraryAddress("libthemis.so")` 实测返回 0（拿不到模块表），
     * 改用它自己的导出 `JNI_OnLoad` 作为「落在 themis 里」的地标。 */
    uintptr_t tb = getLibraryAddress("libthemis.so");
    if (tb == 0) {
        void* jl = getSymAddress("libthemis.so", "JNI_OnLoad", false);
        if (jl) tb = reinterpret_cast<uintptr_t>(jl) & ~static_cast<uintptr_t>(0xFFFFF);
    }
    g_themisBase.store(tb);
    void* pm = getSymAddress("libc.so", "memcmp", false);
    if (pm && DobbyHookGuarded("memcmp.probe", pm, reinterpret_cast<void*>(Hooked_Memcmp),
                               reinterpret_cast<void**>(&g_memcmpOrig))) {
        LOGI(TPL_LOG " memcmp 探针已装：orig=%p themisBase=%p（记账阈值 256B；spoof=%d）",
             reinterpret_cast<void*>(g_memcmpOrig), reinterpret_cast<void*>(tb),
             static_cast<int>(MemcmpSpoofEnabled()));
    }
    void* po = getSymAddress("libc.so", "__open_2", false);
    if (po && DobbyHookGuarded("open2.probe", po, reinterpret_cast<void*>(Hooked_Open2),
                               reinterpret_cast<void**>(&g_open2Orig))) {
        LOGI(TPL_LOG " __open_2 探针已装：orig=%p", reinterpret_cast<void*>(g_open2Orig));
    }
    void* pa = getSymAddress("libc.so", "__openat_2", false);
    if (pa && DobbyHookGuarded("openat2.probe", pa, reinterpret_cast<void*>(Hooked_Openat2),
                               reinterpret_cast<void**>(&g_openat2Orig))) {
        LOGI(TPL_LOG " __openat_2 探针已装：orig=%p", reinterpret_cast<void*>(g_openat2Orig));
    }
    /* ★r20b：`pthread_create` 探针已升级为 §⑦.6g 的**闸**（单独挂钩、带「拒绝出生」能力）。
     *  此处不再重复挂钩 —— 同一函数挂两次＝互踩，且 r20 已证四个探针同装必然死锁。 */
    void* pm2 = getSymAddress("libc.so", "mprotect", false);
    if (pm2 && DobbyHookGuarded("mprotect.probe", pm2, reinterpret_cast<void*>(Hooked_Mprotect),
                                reinterpret_cast<void**>(&g_mprotectOrig))) {
        LOGI(TPL_LOG " mprotect 探针已装：orig=%p", reinterpret_cast<void*>(g_mprotectOrig));
    }
}

/* ★r20 L9 判决实验：把 libil2cpp .text 里的 4 字节**按原值写回**（内容零变化，但确实执行了
 *  mprotect + 写代码页）。用途：区分校验的性质 ——
 *    · 仍然退出 ⇒ 检测的是「代码页被写 / 页属性被改」这一**事件**（与内容无关）；
 *    · 正常存活 ⇒ 检测的是**内容**（校验和/逐字节比对），那我们改的字节才是触发源。
 *  目标地址取已解析到的真 API 桩（get_corlib，必在 libil2cpp 可执行段内）。 */
static void InstallSameValueWriteTest() {
    if (!EnsureApi()) { LOGW(TPL_LOG " L9: api 未就绪，跳过"); return; }
    void* t = reinterpret_cast<void*>(GetApi().get_corlib);
    if (!t) { LOGW(TPL_LOG " L9: get_corlib 为空，跳过"); return; }
    uint32_t w = 0;
    memcpy(&w, t, sizeof(w));
    LOGW(TPL_LOG " L9 同值写测试：target=%p 现值=%08x（写回同值，内容不变）", t, w);
    const bool ok = CodePatchU32("L9.same", t, w);
    LOGW(TPL_LOG " L9 同值写结果=%d（1=已执行 mprotect+写页）", static_cast<int>(ok));
    ClearSoftDirty("L9-after-write");
    {   // 打印目标所在页的权限（验证 CodePatchU32 的 RX 还原是否真的生效）
        FILE* mf = fopen("/proc/self/maps", "re");
        if (mf) {
            char ln[512];
            const unsigned long tgt = reinterpret_cast<unsigned long>(t);
            while (fgets(ln, sizeof(ln), mf)) {
                unsigned long s = 0, e = 0; char pm[8] = {0};
                if (sscanf(ln, "%lx-%lx %7s", &s, &e, pm) != 3) continue;
                if (tgt >= s && tgt < e) { LOGW(TPL_LOG " L9 目标页权限=%s (%lx-%lx)", pm, s, e); break; }
            }
            fclose(mf);
        }
    }
}


static long long NowMonoMs() {
    return static_cast<long long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

// ============================================================================
//  ⑧ 对外接口（定制版 4 项功能）
// ============================================================================
bool nhsy2dz_TryInit(JavaVM* /*vm*/) {
    if (g_libReady.load()) return true;
    if (!isLibraryLoaded(TPL_TARGET_LIB)) return false;

    const int safemask = SafeMask();
    LOGI(TPL_LOG " safe mask=%d（0=正常）", safemask);
    if (!(safemask & 1)) InstallFaultGuard();
    if (!(safemask & 2)) StartSoftDirtyCleaner();
    if (!(safemask & 16)) {
        InstallLogAbortShield();
        InstallExitShield();
    }
    if (!(safemask & 16)) InstallExitGroupGuard();
    if (DiagLevel() == 9) InstallSameValueWriteTest();
    g_libReady.store(true);
    if (!(safemask & 8)) SyncHooks();
    if (!(safemask & 16)) InstallPthreadCreateGate();
    LOGI(TPL_LOG " lib ready (by-name hooks only, lazy install)");
    return true;
}

bool nhsy2dz_IsReady() {
    return g_libReady.load();
}

void nhsy2dz_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case NHSY2DZ_FEAT_INV:
            if (!enabled && g_inv.load())
                GuardedVoid("inv.unlatch.toggle", [&]{ InvLatchRelease("toggle_off"); });
            g_inv.store(enabled);
            break;
        case NHSY2DZ_FEAT_JUMP: g_jump.store(enabled); break;
        case NHSY2DZ_FEAT_CHAR: g_chars.store(enabled); break;
        case NHSY2DZ_FEAT_WLV:
            if (enabled) {
                g_wlv.store(true);
                g_wlvClickAtMs.store(static_cast<int64_t>(NowMonoMs()), std::memory_order_relaxed);
                g_wlvClickPending.store(1, std::memory_order_release);
                LOGI(TPL_LOG " wlv: 按钮点击 → 待执行「升一级」武器实例=%p tramp=%p",
                     reinterpret_cast<void*>(g_wlvWeaponInst.load(std::memory_order_relaxed)),
                     (void*)g_origWlvLevelUpWeapon);
                GuardedVoid("wlv.syncHooks", [&]{ SyncHooks(); });
            }
            break;
        default: break;
    }
    LOGI(TPL_LOG " feature[%d] = %d", featNum, (int)enabled);
    SyncHooks();
}

void nhsy2dz_OnValueChanged(int /*featNum*/, int /*value*/) {
    SyncHooks();
}

void nhsy2dz_Tick(const bool* features, const int* /*values*/) {
    if (!features) return;

    g_inv.store(features[NHSY2DZ_FEAT_INV]);
    g_jump.store(features[NHSY2DZ_FEAT_JUMP]);
    g_chars.store(features[NHSY2DZ_FEAT_CHAR]);
    // 武器升级是按钮：features[WLV] 恒为 0，绝不能用它覆盖 g_wlv（由点击置真）

    // 兜底：库晚于首帧映射时，这里补一次
    if (!g_libReady.load() && isLibraryLoaded(TPL_TARGET_LIB)) {
        InstallFaultGuard();
        g_libReady.store(true);
        LOGI(TPL_LOG " lib ready (via Tick fallback)");
    }
    // 兜底：开关已关但回滚表里还有「被我们写成 1」的 Hearts ⇒ 回滚
    if (!g_inv.load() && g_invLatchCount.load(std::memory_order_relaxed) > 0)
        GuardedVoid("inv.unlatch.tick", [&]{ InvLatchRelease("tick_guard"); });
    if (!(SafeMask() & 8)) GuardedVoid("tick.syncHooks", [&]{ SyncHooks(); });

    // 解锁全部角色：单例权益字段的轻量维持
    if (g_chars.load()) GuardedVoid("tick.charEntitlement", [&]{ PushCharacterUnlockEntitlement(); });
}

void nhsy2dz_ForceClear() {
    GuardedVoid("inv.unlatch.clear", [&]{ InvLatchRelease("force_clear"); });
    g_inv.store(false);
    g_wlvClickPending.store(0, std::memory_order_release);
    g_jump.store(false);
    g_wlv.store(false);
    g_chars.store(false);
    g_reenter.store(false);
}

// ============================================================================
//  新 mod-menu 私有 JNI 桥
// ============================================================================
static std::atomic<bool> g_nhsy2dzWorkerStarted{false};

static void* Nhsy2DzHookWorker(void* /*arg*/) {
    while (!isLibraryLoaded(TPL_TARGET_LIB)) sleep(1);
    usleep(5000000);
    for (int i = 0; i < 120 && !g_libReady.load(); ++i) {
        if (nhsy2dz_TryInit(nullptr)) break;
        usleep(2000000);
    }
    for (;;) {
        bool f[NHSY2DZ_FEAT_COUNT] = {};
        int v[NHSY2DZ_FEAT_COUNT] = {};
        f[NHSY2DZ_FEAT_INV] = g_inv.load();
        f[NHSY2DZ_FEAT_JUMP] = g_jump.load();
        f[NHSY2DZ_FEAT_CHAR] = g_chars.load();
        nhsy2dz_Tick(f, v);
        usleep(200000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* /*vm*/, void* /*reserved*/) {
    bool expect = false;
    if (g_nhsy2dzWorkerStarted.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, Nhsy2DzHookWorker, nullptr) == 0) pthread_detach(th);
    }
    LOGI(TPL_LOG " hook so loaded (new mod-menu private hook, nhsy2-dz vc1042)");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_nhsy2dz_Nhsy2DzHooks_nativeSync(JNIEnv* /*env*/, jclass /*cls*/,
        jint inv, jint jump, jint chars) {
    nhsy2dz_OnFeatureChanged(NHSY2DZ_FEAT_INV, inv != 0);
    nhsy2dz_OnFeatureChanged(NHSY2DZ_FEAT_JUMP, jump != 0);
    nhsy2dz_OnFeatureChanged(NHSY2DZ_FEAT_CHAR, chars != 0);
    LOGI(TPL_LOG " state inv=%d jump=%d chars=%d",
         (int)(inv != 0), (int)(jump != 0), (int)(chars != 0));
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_nhsy2dz_Nhsy2DzHooks_nativeUpgrade(JNIEnv* /*env*/, jclass /*cls*/) {
    nhsy2dz_OnFeatureChanged(NHSY2DZ_FEAT_WLV, true);
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_nhsy2dz_Nhsy2DzHooks_nativeClear(JNIEnv* /*env*/, jclass /*cls*/) {
    nhsy2dz_ForceClear();
}
