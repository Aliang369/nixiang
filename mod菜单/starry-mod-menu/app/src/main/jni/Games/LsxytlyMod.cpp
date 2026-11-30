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

#include "LsxytlyMod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <mutex>      // §④ 装钩互斥
#include <setjmp.h>   // §④ sigsetjmp 保护区
#include <signal.h>
#include <sys/mman.h>   // veneer: mprotect/mmap
#include <cerrno>   // §④ 致命信号兜底
#include <ctime>    // 注入时机（time）

#include "Dobby/dobby.h"
#include "xDL/xdl.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;

// 生成器把 [Lsxytly] 替换为本游戏标签（如 [jfqs]），日志过滤用 adb logcat -s Mod_Menu
#define TPL_LOG "[Lsxytly]"

// 注册表模式不依赖 GameConfig.h（legacy 配置中心）。
// Cocos 系生成后把下面这处（含各 hook 内引用）统一换成目标库名。
#define TPL_TARGET_LIB "libxlua.so"   // 本作 Lua VM 在 libxlua.so（导出全套 lua 5.3 C API）

// ============================================================================
//  ① 开关与 orig 指针
//     g_libReady = 「库已映射」≠「已挂钩」；全开关关闭时应当保持 0 个 hook。
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_veneerInstalled{false};
static std::atomic<bool> g_inv{false};       // 无敌
static std::atomic<int>  g_mul{0};           // 秒杀开关（0/1，Toggle_秒杀）
static std::atomic<bool> g_killAll{false};   // 全屏秒杀（遍历全场存活怪判死）
static std::atomic<bool> g_noCd{false};      // 技能无 CD（清 CD + SP 回满）
static std::atomic<int>  g_speedMul{1};     // 移速倍率（1=不改，2..5 加速）
static std::atomic<bool> g_reenter{false};

typedef void (*TakeDamage_t)(void* self, void* damageData, void* method);
static TakeDamage_t g_origTakeDamage = nullptr;

// ============================================================================
//  ② 字段偏移与 RVA
//     TODO：全部来自 dump.cs / IDA / Trace 实测，禁止猜；换包必须重 dump。
// ============================================================================
enum : size_t {
    kOffHurtValue = 0x30,   // 示例：伤害字段偏移（本游戏实测后改）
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

static bool HookAtRva(const char* tag, uintptr_t rva, uint32_t expectInsn,
                      void* hook, void** orig) {
    void* va = FileOffToVa(TPL_TARGET_LIB, rva);
    if (!va) {
        LOGW(TPL_LOG " %s rva 0x%lX not in RX — try by-name", tag, (unsigned long)rva);
        return false;
    }
    if (expectInsn) {
        uint32_t got = 0;
        if (!ReadU32Guarded(tag, va, &got)) return false;   // 读序言也走保护区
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
    return HookByName(s.tag, s.ns, s.cls, s.method, s.argc, s.hookFn, s.origPtr);
}

// ============================================================================
//  ⑥ Lua 注入（本作 3 个功能全在 Lua 层；静态依据 10_docs/蓝色星原/斌哥改包抓点.md）
//     无敌     = EM.SetHeroIgnoreHurt(true/false)，用 EM.IsHeroIgnoreHurt 做双向还原
//     秒杀     = 每 tick 记每只怪 hp，hp 下降即 EU.KillAliveEntity(h, 英雄entityId)
//     全屏秒杀 = 对 EM.GetAllMonsters() 全部存活怪判死
//     机制：Dobby 钩 libxlua!lua_pcallk 拿 lua_State* → 一次性 luaL_loadstring + lua_pcall
//           → 载荷用游戏自己的 Timer.repeated(0.1) 轮询；开关由本 so 注册的全局 C 函数
//             LSX_SW() 提供（rawget 读取，避免污染游戏全局表）
// ============================================================================
#include <dlfcn.h>

typedef struct lua_State lua_State;
typedef int (*lua_CFunction)(lua_State*);
typedef int (*lua_pcallk_t)(lua_State*, int, int, int, intptr_t, void*);
typedef int (*luaL_loadstring_t)(lua_State*, const char*);
typedef void (*lua_setglobal_t)(lua_State*, const char*);
typedef int (*lua_getglobal_t)(lua_State*, const char*);
typedef int (*lua_type_t)(lua_State*, int);
typedef void (*lua_pushboolean_t)(lua_State*, int);
typedef void (*lua_pushinteger_t)(lua_State*, long long);
typedef void (*lua_pushcclosure_t)(lua_State*, lua_CFunction, int);
typedef void (*lua_settop_t)(lua_State*, int);
typedef const char* (*lua_tolstring_t)(lua_State*, int, size_t*);
typedef int (*lua_gettop_t)(lua_State*);
typedef long long (*lua_tointeger_t)(lua_State*, int);

static lua_pcallk_t       g_origPcallk       = nullptr;
static luaL_loadstring_t  p_luaL_loadstring  = nullptr;
static lua_setglobal_t    p_lua_setglobal    = nullptr;
static lua_getglobal_t    p_lua_getglobal    = nullptr;
static lua_type_t         p_lua_type         = nullptr;
static lua_pushboolean_t  p_lua_pushboolean  = nullptr;
static lua_pushinteger_t  p_lua_pushinteger  = nullptr;
static lua_pushcclosure_t p_lua_pushcclosure = nullptr;
static lua_settop_t       p_lua_settop       = nullptr;
static lua_tolstring_t    p_lua_tolstring    = nullptr;
static lua_gettop_t       g_origGettop       = nullptr;
static lua_tointeger_t    p_lua_tointeger    = nullptr;

static std::atomic<bool> g_injected{false};
static std::atomic<int>  g_pcallCount{0};
static thread_local bool t_injecting = false;

// 开关函数：LSX_SW() → (无敌, 秒杀, 全屏秒杀)，载荷按 sw[1..3] 读
static int LSX_SW(lua_State* L) {
    if (!p_lua_pushboolean) return 0;
    p_lua_pushboolean(L, g_inv.load()     ? 1 : 0);
    if (p_lua_pushinteger) p_lua_pushinteger(L, (long long) g_mul.load());
    else if (p_lua_pushboolean) p_lua_pushboolean(L, g_mul.load() > 1 ? 1 : 0);
    p_lua_pushboolean(L, g_killAll.load() ? 1 : 0);
    p_lua_pushboolean(L, g_noCd.load() ? 1 : 0);
    if (p_lua_pushinteger) p_lua_pushinteger(L, (long long) g_speedMul.load());
    else if (p_lua_pushboolean) p_lua_pushboolean(L, g_speedMul.load() > 1 ? 1 : 0);
    return 5;
}

// 载荷：语义与斌哥包一致（抓点文档 §5），开关位换成本作顺序
static const char* kLuaPayload =
R"LSX(
-- 开关函数由 C 侧作为 chunk 的第 1 个参数传入：游戏禁止新增全局变量（实测
-- 「不能添加全局变量 LSX_SW」），所以不能用 lua_setglobal 注册。
local GetSW = ...
local EM, EU
pcall(function() EM = CS.Lens.Gameplay.Modules.BigWorld.EntityManager end)
pcall(function() EU = CS.Lens.Gameplay.Modules.BigWorld.EntityUtility end)
if EM == nil then
  pcall(function() CS.UnityEngine.Debug.LogError('[LSX] EntityManager 取不到，功能不启动') end)
  return
end

local function W(s)
  pcall(function() CS.UnityEngine.Debug.Log('[LSX] ' .. tostring(s)) end)
end

-- 开关：LSX_SW() 返回 3 个标量（不是 table），必须用 pcall 展开全部返回值。
-- 写成 local sw = GetSW() 只留第 1 个 boolean，下一行 sw[1] 直接抛错并被 pcall 吃掉。
local function SW()
  if GetSW == nil then return false, false, false, false, 1 end
  local ok, a, b, c, d, e = pcall(GetSW)
  if not ok then return false, false, false, false, 1 end
  local mul = tonumber(e) or 1
  if mul < 1 then mul = 1 end
  if mul > 10 then mul = 10 end
  return a == true, (tonumber(b) or 0) ~= 0, c == true, d == true, math.floor(mul)
end

local lastHp, lastKill, swLast = {}, {}, {}
local kills, errCount = 0, 0
local allDbg = 0
-- 技能无CD：把在 CD 的技能逐拍重置 + SP 回满（大招需要能量）
local spTick = 0
local function applyNoCD(he)
  local sp = he.data.skillProperty
  if sp == nil then return end
  local sks = sp.skills
  if sks ~= nil then
    for i = 0, sks.Count - 1 do
      local sk = sks[i]
      local ok, incd = pcall(function() return sk.coolDown:InCD() end)
      if ok and incd then pcall(function() sk:ResetCDToDefault() end) end
    end
  end
  spTick = spTick + 1
  if spTick % 5 == 0 then
    pcall(function()
      local ap = he.data.aliveProperty
      if ap ~= nil then ap:SetSp(ap.maxSp, true) end
    end)
  end
end

-- 移速：AliveProperty 战斗属性 SPEED_RATIO 强制值（万分之一单位，叠加在 1.0 上；倍率 N → (N-1)*10000）
local speedId, speedHandle, speedApplied, speedHero = nil, nil, 1, nil
local function applySpeed(he, mul)
  if mul == nil or mul < 1 then mul = 1 end
  local ap = he.data.aliveProperty
  if ap == nil then return end
  local eid = nil
  pcall(function() eid = he.data.entityId end)
  if speedId == nil then
    pcall(function()
      speedId = CS.System.Convert.ToInt32(CS.Lens.Gameplay.Modules.BigWorld.EBattlePropertyType.SPEED_RATIO)
    end)
  end
  if speedId == nil then return end
  if speedApplied ~= mul or speedHero ~= eid then
    if speedHandle ~= nil then
      pcall(function() ap:RemoveBattlePropertyForceValue(speedId, speedHandle) end)
      speedHandle = nil
    end
    speedApplied = mul
    speedHero = eid
    if mul > 1 then
      local ok, h = pcall(function() return ap:AddBattlePropertyForceValue(speedId, (mul - 1) * 10000.0) end)
      if ok then speedHandle = h else speedApplied = 1 end
    end
  end
end

-- 无敌记账 / 秒杀记账（原先在诊断代码段里，收尾清理时被一并删掉，这里补回）
local invApplied, lastAtkId = nil, nil
local invFail, invReset = 0, 0

local function killIt(h, id, atkId, why)
  local now = os.clock()
  if lastKill[id] and now - lastKill[id] < 2 then return end   -- 死亡动画期 isAlive 可能仍为 true
  lastKill[id] = now
  kills = kills + 1
  local e = h and h.entity
  local ok, err = pcall(EU.KillAliveEntity, h, atkId)
  local alive, hp = nil, nil
  pcall(function()
    if e ~= nil then
      alive = e.isAlive
      hp = e.data.aliveProperty.hp
    end
  end)
  -- KillAliveEntity 对 boss 会「返回成功但不死」⇒ 回读校验后兜底判死
  if (not ok) or alive == true then
    pcall(EM.TriggerDead, id)
    pcall(function()
      if e ~= nil then
        alive = e.isAlive
        hp = e.data.aliveProperty.hp
      end
    end)
  end
  if kills <= 5 or kills % 20 == 1 then
    W(why .. ' kill #' .. kills .. ' id=' .. tostring(id) .. ' ok=' .. tostring(ok) ..
      ' alive=' .. tostring(alive) .. ' hp=' .. tostring(hp) ..
      (ok and '' or (' err=' .. tostring(err))))
  end
end

local tickN = 0
local function body()
  if tickN < 30 then return end          -- 注入后再稳 3s 才动游戏（避开加载收尾窗口）
  local inv, killOn, all, noCd, speedMul = SW()   -- 5 个返回值：无敌/秒杀/全屏/无CD/移速倍率
  local hero = EM.ControllingHeroEntity
  local he = hero and hero.entity
  if he ~= nil then
    if noCd then applyNoCD(he) end
    applySpeed(he, speedMul)
  end

  if swLast[1] ~= inv or swLast[2] ~= killOn or swLast[3] ~= all or swLast[4] ~= noCd or swLast[5] ~= speedMul then
    swLast[1], swLast[2], swLast[3], swLast[4], swLast[5] = inv, killOn, all, noCd, speedMul
    W('开关 无敌=' .. tostring(inv) .. ' 秒杀=' .. tostring(killOn) ..
      ' 全屏秒杀=' .. tostring(all) .. ' 无CD=' .. tostring(noCd) .. ' 移速=' .. tostring(speedMul))
  end

  -- 无敌：SetHeroIgnoreHurt 是全局开关。EM.IsHeroIgnoreHurt 字段在本作读不到（恒 nil），
  -- 不能拿它判「当前是否已开」——否则 elseif 恒假、关菜单后永远关不掉。改成本地记账 + 探测重设。
  if inv then
    if invApplied ~= true then
      local okSet = pcall(EM.SetHeroIgnoreHurt, true)
      if okSet then
        invApplied = true
        W('无敌 开 SetHeroIgnoreHurt(true)')
      else
        invFail = invFail + 1
        if invFail <= 2 or invFail % 300 == 0 then
          W('无敌 开失败 #' .. invFail .. ' SetHeroIgnoreHurt 调用异常（查命名空间/方法名）')
        end
      end
    else
      local okCur, cur = pcall(function() return EM.IsHeroIgnoreHurt end)
      if okCur and cur ~= nil and cur ~= true then      -- 游戏侧把它重置了才补设
        pcall(EM.SetHeroIgnoreHurt, true)
        invReset = invReset + 1
        if invReset <= 3 or invReset % 300 == 0 then W('无敌 重设 #' .. invReset) end
      end
    end
  elseif invApplied ~= false then
    pcall(EM.SetHeroIgnoreHurt, false)
    invApplied = false
    W('无敌 关 SetHeroIgnoreHurt(false)')
  end

  if not (killOn or all) then return end

  if he == nil then return end
  local atkId = he.data.entityId

  if lastAtkId ~= atkId then            -- 换局/换角色：清基线，防跨局残留误判
    lastAtkId = atkId
    for k in pairs(lastHp) do lastHp[k] = nil end
    for k in pairs(lastKill) do lastKill[k] = nil end
  end

  local list = EM.GetAllMonsters()
  local n = list and list.Count or 0
  if n <= 0 then return end

  if all then
    -- [DIAG] 看列表里到底有什么：boss 若不在 GetAllMonsters()，全屏秒杀永远打不到它
    allDbg = allDbg + 1
    if allDbg <= 3 or allDbg % 50 == 0 then
      local nm = {}
      for i = 0, n - 1 do
        local h = list[i]
        local e = h and h.entity
        local t = '?'
        pcall(function() t = tostring(e.data:GetType().Name) end)
        nm[#nm + 1] = t
        if #nm >= 10 then break end
      end
      W('全屏 count=' .. n .. ' types=' .. table.concat(nm, ','))
    end
    -- 先快照存活目标再逐个判死：边杀边正向遍历会因 List 移除而索引漂移
    local snap = {}
    for i = 0, n - 1 do
      local h = list[i]
      local e = h and h.entity
      if e ~= nil and e.isAlive then
        local id = e.data.entityId
        lastHp[id] = e.data.aliveProperty.hp
        snap[#snap + 1] = { h, id }
      end
    end
    for i = 1, #snap do killIt(snap[i][1], snap[i][2], atkId, '全屏') end
    return
  end

  for i = 0, n - 1 do
    local h = list[i]
    local e = h and h.entity
    if e ~= nil and e.isAlive then
      local id = e.data.entityId
      local hp = e.data.aliveProperty.hp
      local last = lastHp[id]
      lastHp[id] = hp
      if killOn and last ~= nil and hp < last then
        killIt(h, id, atkId, '秒杀')
      end
    end
  end
end

-- 不能再用裸 pcall 包业务：错误会被静默吞掉（本次 bug 就是这么被埋掉的）
local function tick()
  tickN = tickN + 1
  rawset(_G, '__LSX_BEAT', os.time())    -- 心跳：native 侧靠它判断 Timer 回调是否还活着
  local ok, err = xpcall(body, function(e)
    local d = rawget(_G, 'debug')
    return tostring(e) .. (d and d.traceback and ('\n' .. d.traceback()) or '')
  end)
  if not ok then
    errCount = errCount + 1
    if errCount <= 3 or errCount % 100 == 0 then
      W('tick 错误 #' .. errCount .. ' ' .. tostring(err))
    end
  end
end

pcall(function()
  CS.UnityEngine.Debug.Log('[LSX] 载荷启动 EntityUtility=' .. tostring(EU ~= nil) ..
    ' GetSW=' .. tostring(GetSW))
end)

-- 停摆自愈入口：Timer 被场景切换清空后，native 侧心跳检测到丢失就调它，
-- 一次性「跑一轮 tick + 重新挂 Timer」，恢复延迟从「下一段脚本加载」缩短到即时。
rawset(_G, '__LSX_PUMP', function()
  pcall(body)
  pcall(function() Timer.repeated(0.1, tick) end)
  rawset(_G, '__LSX_BEAT', os.time())
end)

local okT, errT = pcall(function() Timer.repeated(0.1, tick) end)
if okT then
  rawset(_G, '__LSX_BEAT', os.time())
  rawset(_G, '__LSX_OK', true)                  -- C 侧认这个握手才认为注入成功
else
  pcall(function()
    CS.UnityEngine.Debug.LogError('[LSX] Timer.repeated 失败 ' .. tostring(errT))
  end)
end
)LSX";

// 就绪判据：游戏 Lua 全局 Timer 已存在（bootstrap 完成）—— 比固定延迟可靠
static bool LuaReady(lua_State* L) {
    if (!p_lua_getglobal || !p_lua_type || !p_lua_settop) return false;
    p_lua_getglobal(L, "Timer");
    int ty = p_lua_type(L, -1);
    p_lua_settop(L, -2);   // pop 掉刚压入的全局
    return ty == 5;        // LUA_TTABLE
}

static time_t g_firstHit = 0;
static time_t g_lastHit  = 0;

// 注入时机：等脚本 bootstrap 「安静下来」再执行载荷。
// 过早注入 ⇒ Timer 第一次 tick 在 il2cpp 半初始化期调用托管方法 ⇒ 方法指针 null
// ⇒ 跳 null+0x38（实测 SIGSEGV fault addr 0x38，UnityMain，两次必现）。
static void TryInjectOnThread(lua_State* L) {
    if (t_injecting || g_injected.load() || !L) return;
    if (!LuaReady(L)) return;                     // Timer 未就绪就等下一次 xluaL_loadbuffer

    t_injecting = true;
    // 不开全局：chunk 先入栈，再把 LSX_SW 作为它的第 1 个实参压栈，pcall 带 1 个参数。
    int rc = p_luaL_loadstring ? p_luaL_loadstring(L, kLuaPayload) : -1;
    if (rc == 0 && p_lua_pushcclosure) {
        p_lua_pushcclosure(L, LSX_SW, 0);
        if (g_origPcallk) rc = g_origPcallk(L, 1, 0, 0, 0, nullptr);
    }
    if (rc == 0) {
        // 载荷在 EM 取不到时会「正常返回」⇒ 不能只看 rc，必须认载荷末尾的握手标志，
        // 否则注入过早会被永久判成功、再也不重试。
        bool okFlag = false;
        if (p_lua_getglobal && p_lua_type && p_lua_settop) {
            p_lua_getglobal(L, "__LSX_OK");
            okFlag = (p_lua_type(L, -1) == 1);      // LUA_TBOOLEAN
            p_lua_settop(L, -2);                    // 弹掉刚压入的全局值
        }
        if (okFlag) {
            g_injected.store(true);
            LOGI(TPL_LOG " lua payload injected (pcall=%d)", g_pcallCount.load());
        } else {
            LOGW(TPL_LOG " payload 已执行但未置 __LSX_OK（EM 未就绪?）— 等下次 loadbuffer 重试");
        }
    } else {
        const char* err = (rc != 0 && p_lua_tolstring) ? p_lua_tolstring(L, -1, nullptr) : nullptr;
        LOGW(TPL_LOG " lua inject failed rc=%d timerReady=%d err=%s",
             rc, (int) LuaReady(L), err ? err : "-");
        if (p_lua_settop) p_lua_settop(L, -2);      // 弹掉 luaL_loadstring 压入的错误消息
    }
    t_injecting = false;
}

static intptr_t Hooked_lua_pcallk(lua_State* L, int nargs, int nresults, int errfunc,
                                  intptr_t ctx, void* k) {
    int n = g_pcallCount.fetch_add(1) + 1;
    if (n == 1) LOGI(TPL_LOG " first lua_pcallk hit (hook alive)");
    if (!t_injecting && !g_injected.load()) TryInjectOnThread(L);   // 就地在本 Lua 线程注入
    return g_origPcallk(L, nargs, nresults, errfunc, ctx, k);
}

// 备选命中点：houdini 下 lua_pcallk 若因翻译缓存不触发，用更高频的 lua_gettop 拿 L 注入
static int Hooked_lua_gettop(lua_State* L) {
    int n = g_pcallCount.fetch_add(1) + 1;
    if (n == 1) LOGI(TPL_LOG " first lua_gettop hit (hook alive)");
    if (!t_injecting && !g_injected.load()) TryInjectOnThread(L);
    return g_origGettop ? g_origGettop(L) : 0;
}

// ============================================================================
//  ⑦-b  xluaL_loadbuffer veneer（实测唯一被调用的 Lua 入口）
//  斌哥手法：把 12 字节的 xluaL_loadbuffer 首指令改成 4 字节 B，跳进自己 mmap 的 veneer。
//  Dobby 需要 16 B 空间，装不下 12 B 函数；B 只能跳 ±128 MB，所以 veneer 必须就近 mmap。
//  这里的 veneer 自己做三件事：存寄存器 → 调 handler(lua_State*) → 执行被覆盖的原印令 → 跳回 +4。
// ============================================================================
static const uint8_t kVeneerBlob[] = {
    // stp x29,x30,[sp,#-16]!  ← 必须存 LR：blr 调用 handler 会覆盖 x30，
    //                            不恢复的话 resume 处把垃圾 x30 存栈，return 跳野址（实测首调即崩）
    0xfd, 0x7b, 0xbf, 0xa9,
    0xe0, 0x07, 0xbf, 0xa9,   // stp x0,x1,[sp,#-16]!
    0xe2, 0x0f, 0xbf, 0xa9,   // stp x2,x3
    0xe4, 0x17, 0xbf, 0xa9,   // stp x4,x5
    0xe6, 0x1f, 0xbf, 0xa9,   // stp x6,x7
    0xe8, 0x27, 0xbf, 0xa9,   // stp x8,x9
    0x09, 0x00, 0x00, 0x58,   // ldr x9, handler   (0x18, imm19 由 SetLdrLiteral 回填)
    0x20, 0x01, 0x3f, 0xd6,   // blr x9
    0xe8, 0x27, 0xc1, 0xa8,   // ldp x8,x9,[sp],#16
    0xe6, 0x1f, 0xc1, 0xa8,   // ldp x6,x7
    0xe4, 0x17, 0xc1, 0xa8,   // ldp x4,x5
    0xe2, 0x0f, 0xc1, 0xa8,   // ldp x2,x3
    0xe0, 0x07, 0xc1, 0xa8,   // ldp x0,x1
    0xfd, 0x7b, 0xc1, 0xa8,   // ldp x29,x30,[sp],#16
    0x42, 0x7c, 0x40, 0x93,   // sxtw x2, w2   ← kVenOrig，会被原函数前 8B 覆盖
    0xe4, 0x03, 0x1f, 0xaa,   // mov  x4, xzr
    0x09, 0x00, 0x00, 0x58,   // ldr x9, resume (0x40)
    0x20, 0x01, 0x1f, 0xd6,   // br x9
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};
enum : size_t { kVenOrig = 0x38, kVenHandler = 0x50, kVenRet = 0x58 };

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

// 128MB 内的空洞：雷电上普通 mmap 的 hint 会被内核忽略（实测落到 568MB 外），
// MAP_FIXED_NOREPLACE 又返回 EINVAL；所以自己扫 maps 找 gap，再用 MAP_FIXED 精确落在空洞里。
// 就近取一页：从 target 两侧按 64KB 步长由近到远试，用 mincore 判断该页是否已映射，
// 未映射才 MAP_FIXED 落地 —— 比扫 maps 找 gap 简单且必定拿到最近的可空洞。

// ============================================================================
//  ⑦-a  提前占位（照斌哥的时机）
//  他在 libxlua 加载之前就 mmap 了 1.2MB 匿名段（0x4000453ce000，紧邻后来的 libxlua），
//  B 只跳 2.27MB。我们是「等库加载完再找空位」⇒ 周围 120MB 全被 libil2cpp/libxlua 占满。
//  所以在 so 加载时（libil2cpp 已在、libxlua 未来）先在 libil2cpp 末尾之后占一页。
// ============================================================================
static void* g_preVeneer = nullptr;





static void EnsurePreallocVeneerPage() {
    // 照斌哥的时机：库加载早期先占一页（他占 1.2MB @0x4000453ce000，libxlua 后来落在其后）。
    // 本作 libxlua 固定落在 0x400046e40000；libil2cpp 结束于 0x400041xxxxxx，
    // 中间这段在 so 加载时基本是空的 —— 逐个 64KB 用 mincore 找第一页未映射的占下来。
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return;
    char line[512];
    uintptr_t libEnd = 0;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, "libil2cpp.so")) continue;
        unsigned long long a = 0, b = 0;
        if (std::sscanf(line, "%llx-%llx", &a, &b) != 2) continue;
        if (a >= 0x400050000000ULL) continue;   // 另一份 libil2cpp 在 0x79xx 原生空间，与 libxlua 不同空间
        if ((uintptr_t) b > libEnd) libEnd = (uintptr_t) b;
    }
    std::fclose(fp);
    if (!libEnd) { LOGW(TPL_LOG " prealloc: libil2cpp not mapped yet"); return; }

    const uintptr_t kUpper = 0x400048000000ULL;      // 留出 libxlua(0x400046e4) 之后的空间
    uintptr_t found = 0;
    for (uintptr_t a = (libEnd + 0x10000) & ~0xFFFULL; a < kUpper; a += 0x10000ULL) {
        unsigned char vec = 0;
        if (mincore((void*) a, 0x1000, &vec) == 0) continue;   // 已映射
        if (errno != ENOMEM) continue;
        void* q = mmap((void*) a, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
        if (q == (void*) a) { found = a; break; }
    }
    if (!found) { LOGW(TPL_LOG " prealloc: no free page in [%p,%p)", (void*) libEnd, (void*) kUpper); return; }
    g_preVeneer = (void*) found;
    LOGI(TPL_LOG " prealloc: reserved veneer page %p (libil2cpp end=%p)", (void*) found, (void*) libEnd);
}

static void* AllocInGap(uintptr_t target, size_t size) {
    const intptr_t kWin = 0x7800000;       // 120MB（B 的极限 128MB）
    for (intptr_t d = 0x10000; d < kWin; d += 0x10000) {
        for (int dir = 0; dir < 2; ++dir) {
            uintptr_t cand = (dir == 0) ? (target - (uintptr_t) d) : (target + (uintptr_t) d);
            cand &= ~0xFFFULL;
            unsigned char vec = 0;
            if (mincore((void*) cand, 0x1000, &vec) == 0) continue;    // 已映射
            if (errno != ENOMEM) continue;
            void* p = mmap((void*) cand, size, PROT_READ | PROT_WRITE | PROT_EXEC,
                           MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
            if (p == (void*) cand) {
                LOGI(TPL_LOG " near page %p dist=0x%llx", p, (unsigned long long) d);
                return p;
            }
        }
    }
    LOGW(TPL_LOG " no free page within 120MB of %p", (void*) target);
    return nullptr;
}

static bool WriteBranch(void* page, void* target) {
    int64_t delta = (int64_t) ((uintptr_t) page - (uintptr_t) target);
    if (delta > 0x7FFFFFCLL || delta < -0x8000000LL) {
        LOGW(TPL_LOG " veneer too far delta=%lld", (long long) delta);
        return false;
    }
    uintptr_t tp = (uintptr_t) target & ~0xFFFULL;
    bool rwx = mprotect((void*) tp, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
    if (!rwx && mprotect((void*) tp, 0x1000, PROT_READ | PROT_WRITE) != 0) {
        LOGW(TPL_LOG " mprotect code page fail errno=%d", errno);
        return false;
    }
    uint32_t insn = 0x14000000u | ((uint32_t) ((delta >> 2) & 0x03FFFFFF));
    *(volatile uint32_t*) target = insn;
    __builtin___clear_cache((char*) target, (char*) target + 4);
    if (rwx) mprotect((void*) tp, 0x1000, PROT_READ | PROT_EXEC);
    return true;
}

// 两条 ldr x9（veneer 内偏移 20 / 52）在静态表里 imm19 是 0 —— 等于「载入它自己这条
// 指令」⇒ br x9 跳到 0x58000009 野址 ⇒ 第一次触发就把进程打崩（SEGV_MAPERR）。
// imm19 必须按最终槽位重算：目标 = 槽位偏移，PC = 该 ldr 自身偏移。
static void SetLdrLiteral(uint32_t* code, size_t at, size_t slotOff) {
    code[at / 4] = 0x58000009u | ((((uint32_t) (slotOff - at)) >> 2) << 5);
}

static uint8_t s_veneerPage[4096] __attribute__((aligned(4096)));
static bool g_veneerBufReady = false;

static uint32_t EncAdrp(uint32_t rd, uintptr_t pc, uintptr_t addr) {
    int64_t delta = ((int64_t) ((addr) & ~0xFFFULL) - (int64_t) ((pc) & ~0xFFFULL)) >> 12;
    return 0x90000000u | (((uint32_t) delta & 0x3u) << 29) | ((((uint32_t) (delta >> 2)) & 0x7FFFFu) << 5) | rd;
}
static uint32_t EncAddImm(uint32_t rd, uint32_t rn, uint32_t imm) {
    return 0x91000000u | ((imm & 0xFFFu) << 10) | (rn << 5) | rd;
}
static uint32_t EncBr(uint32_t rn) { return 0xD61F0000u | (rn << 5); }

// 12 字节写入：adrp x9, veneer_page / add x9, x9, #off / br x9
// 不用 mmap 就近分配（雷电上 libxlua 周围 128MB 无空洞，AllocNear 必失败）；
// 我们 so 与 libxlua 相距 ~570MB < 4GB，adrp 直接可达。
static bool InstallVeneer(void* target, void* handler) {
    uint32_t* tp32 = (uint32_t*) target;
    // 原函数第 3 条 b 的目标 = 真正实现（luaL_loadbufferx），版本无关地现场算
    uintptr_t resume = (uintptr_t) target + 12;
    uint32_t b3 = tp32[2];
    if ((b3 & 0xFC000000u) == 0x14000000u) {
        int32_t imm = (int32_t) (b3 & 0x03FFFFFFu);
        if (imm & 0x02000000) imm |= (int32_t) 0xFC000000u;
        resume = (uintptr_t) target + 8 + ((intptr_t) imm << 2);
    }

    const int64_t kAdrpReach = 0xFFFFFFFFLL;   // adrp 实际 ±4GB，取半略保守
    auto inReach = [&](uintptr_t a) {
        int64_t r = (int64_t) a - (int64_t) (uintptr_t) target;
        return r < kAdrpReach && r > -kAdrpReach;
    };

    uint8_t* b = nullptr;
    uintptr_t vp = 0;
    bool useAdrp = false;

    // ① 本 so 的静态 veneer 页。实测 libxlua 周围 120MB 全被 libil2cpp 占满（就近 mmap 必失败），
    //    而本 so 与 libxlua 相距 ~570MB ⇒ 12 字节 adrp/add/br 直接可达，不必找洞。
    if (inReach((uintptr_t) s_veneerPage) &&
        mprotect((void*) ((uintptr_t) s_veneerPage & ~0xFFFULL), 0x1000,
                 PROT_READ | PROT_WRITE | PROT_EXEC) == 0) {
        b = s_veneerPage;
        vp = (uintptr_t) b;
        useAdrp = true;
    } else {
        LOGW(TPL_LOG " 静态 veneer 页不可用（RWX 失败或超出 4GB）errno=%d -> 试匿名页", errno);
    }

    // ② 匿名 RWX 页
    if (!b) {
        void* anon = mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (anon != MAP_FAILED) {
            if (inReach((uintptr_t) anon)) {
                b  = (uint8_t*) anon;
                vp = (uintptr_t) anon;
                useAdrp = true;
            } else {
                LOGW(TPL_LOG " 匿名 veneer 页超 4GB -> munmap");
                munmap(anon, 0x1000);
            }
        }
    }

    // ③ 兜底：就近 mmap 一页 + 4 字节 B（±128MB）
    if (!b) {
        void* page = nullptr;
        if (g_preVeneer) {
            intptr_t dd = (intptr_t) g_preVeneer - (intptr_t) target;
            if (dd < 0) dd = -dd;
            if (dd < 0x7800000) page = g_preVeneer;
        }
        if (!page) page = AllocInGap((uintptr_t) target, 0x1000);
        if (!page) { LOGW(TPL_LOG " alloc veneer page fail"); return false; }
        b = (uint8_t*) page;
        vp = (uintptr_t) b;
    }

    std::memcpy(b, kVeneerBlob, sizeof(kVeneerBlob));
    std::memcpy(b + kVenOrig, target, 8);                    // sxtw x2,w2 / mov x4,xzr
    // 静态表里两条 ldr 的 imm19 汇编期未回填（=0）⇒ 载入自身指令当跳转目标 ⇒ 野址崩。
    // 必须按最终槽位重算：0x14 -> handler(0x40)，0x38 -> resume(0x48)。
    SetLdrLiteral((uint32_t*) b, 0x18, kVenHandler);
    SetLdrLiteral((uint32_t*) b, 0x40, kVenRet);
    *(uint64_t*) (b + kVenHandler) = (uint64_t) handler;
    *(uint64_t*) (b + kVenRet) = (uint64_t) resume;
    __builtin___clear_cache((char*) b, (char*) b + sizeof(kVeneerBlob));

    uintptr_t tp = (uintptr_t) target & ~0xFFFULL;
    bool rwx = mprotect((void*) tp, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
    if (!rwx && mprotect((void*) tp, 0x1000, PROT_READ | PROT_WRITE) != 0) {
        LOGW(TPL_LOG " mprotect code page fail errno=%d", errno);
        return false;
    }
    if (useAdrp) {
        tp32[0] = EncAdrp(9, (uintptr_t) target, vp);              // adrp x9, veneer_page
        tp32[1] = EncAddImm(9, 9, (uint32_t) (vp & 0xFFF));        // add  x9, x9, #页内偏移
        tp32[2] = EncBr(9);                                        // br   x9
    } else {
        int64_t delta = (int64_t) (vp - (uintptr_t) target);
        if (delta > 0x7FFFFFCLL || delta < -0x8000000LL) {
            LOGW(TPL_LOG " veneer too far %lld", (long long) delta);
            return false;
        }
        tp32[0] = 0x14000000u | ((uint32_t) ((delta >> 2) & 0x03FFFFFF));
    }
    __builtin___clear_cache((char*) target, (char*) target + 12);
    if (rwx) mprotect((void*) tp, 0x1000, PROT_READ | PROT_EXEC);
    LOGI(TPL_LOG " veneer %p -> %p resume=%p dist=%lld (%s)", b, target, (void*) resume,
         (long long) ((int64_t) vp - (int64_t) (uintptr_t) target), useAdrp ? "adrp 12B" : "B 4B");
    return true;
}


// ============================================================================
//  ⑦ 装钩（按符号名 dlsym：libxlua 导出 lua_pcallk@0x23E1C size=472，≥ Dobby 16B 下限）
//     不用 FileOffToVa：雷电 houdini 下 libxlua 段是 r--p（无 x），按文件偏移找不到
// ============================================================================
// namespace 限制：本 so 是从 code_cache 绝对路径 System.load 的，按 soname dlopen 游戏私有
// 目录的库会失败（库其实已映射）⇒ 扫 /proc/self/maps 取真实路径再按绝对路径 dlopen。
static bool MapsPathOf(const char* soname, char* out, size_t cap) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool ok = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, soname) || std::strstr(line, "(deleted)")) continue;
        char* sp = std::strrchr(line, ' ');
        if (!sp) continue;
        char* p = sp + 1;
        size_t n = std::strlen(p);
        while (n && (p[n - 1] == 10 || p[n - 1] == 13 || p[n - 1] == ' ')) p[--n] = 0;
        if (!std::strchr(p, '/') || n >= cap) continue;
        std::snprintf(out, cap, "%s", p);
        ok = true;
        break;
    }
    std::fclose(fp);
    return ok;
}

// 关键：libxlua 在 maps 里可能有多份（游戏自己 dlopen 一份 + 有人按绝对路径又加载一份）。
// 必须 hook「游戏实际使用的那份」= 最小基址（offset==0 的第一行），符号偏移用 xdl 读文件取，
// 禁止再 dlopen 新实例（那会造出第三份，钩子永远不触发）。
static void* ResolveInLoadedLib(const char* soname, const char* sym, char* pathOut, size_t pathCap) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;
    char line[512];
    unsigned long long bestBase = ~0ULL;
    char bestPath[512] = {0};
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, soname) || std::strstr(line, "(deleted)")) continue;
        unsigned long long start = 0, off = 0;
        char perms[8] = {0};
        if (std::sscanf(line, "%llx-%*llx %7s %llx", &start, perms, &off) < 3) continue;
        if (off != 0 || start >= bestBase) continue;
        char* sp = std::strrchr(line, ' ');
        if (!sp) continue;
        bestBase = start;
        std::snprintf(bestPath, sizeof(bestPath), "%s", sp + 1);
        size_t n = std::strlen(bestPath);
        while (n && (bestPath[n - 1] == 10 || bestPath[n - 1] == 13 || bestPath[n - 1] == ' ')) bestPath[--n] = 0;
    }
    std::fclose(fp);
    if (bestBase == ~0ULL || !bestPath[0]) return nullptr;
    if (pathOut && pathCap) std::snprintf(pathOut, pathCap, "%s", bestPath);
    if (!sym) return (void*) bestBase;
    void* h = xdl_open(bestPath, XDL_DEFAULT);
    if (!h) return nullptr;
    size_t sz = 0;
    void* off = xdl_sym(h, sym, &sz);
    xdl_close(h);
    if (!off) return nullptr;
    uintptr_t a = (uintptr_t) off;
    // xdl 对「已加载的库」返回绝对地址（vaddr+base），对文件句柄返回文件内偏移。
    // 之前一律加 base 导致地址翻倍（0x80008dcd12b8），必须按量级判断。
    if (a >= 0x10000000ULL) return (void*) a;
    return (void*) (bestBase + a);
}

static lua_State* g_lastL = nullptr;   // xLua 重建 LuaEnv 时 L 会变，新 state 必须重新注入

static void VeneerHandler(lua_State* L) {
    int n = g_pcallCount.fetch_add(1) + 1;
    time_t now = time(nullptr);
    if (L != g_lastL) { g_lastL = L; g_injected.store(false); }
    if (g_injected.load()) {
        // 心跳守护：游戏的 Timer 是场景级对象，切战斗后回调会被清空 ⇒ 载荷静默失效。
        // 每 50 次 loadbuffer 检查一次 __LSX_BEAT（tick 每 0.1s 写秒），>5s 没跳就重新注册。
        if ((n % 50) == 0 && p_lua_getglobal && p_lua_type && p_lua_tointeger && p_lua_settop) {
            p_lua_getglobal(L, "__LSX_BEAT");
            long long beat = 0;
            if (p_lua_type(L, -1) == 3) beat = p_lua_tointeger(L, -1);   // LUA_TNUMBER
            p_lua_settop(L, -2);
            long long age = (long long) now - beat;
            if (beat <= 0 || age > 5) {
                LOGW(TPL_LOG " 心跳丢失(beat=%lld age=%lld) -> PUMP 唤醒 hit=%d", beat, age, n);
                bool pumped = false;
                if (p_lua_getglobal && g_origPcallk) {
                    p_lua_getglobal(L, "__LSX_PUMP");
                    if (p_lua_type(L, -1) == 6) {                 // LUA_TFUNCTION
                        int rc = g_origPcallk(L, 0, 0, 0, 0, nullptr);
                        pumped = (rc == 0);
                    }
                    p_lua_settop(L, -2);
                }
                if (!pumped) {
                    g_injected.store(false);                      // PUMP 不可用 ⇒ 整包重注入
                    TryInjectOnThread(L);
                }
            }
        }
        return;
    }
    if (!g_firstHit) g_firstHit = now;

    // 「这一波加载刚开始」：距上次 loadbuffer ≥2s ⇒ 上一段脚本已加载完，此刻注入最安全。
    bool newBurst = (g_lastHit == 0) || ((now - g_lastHit) >= 2);
    g_lastHit = now;
    bool settled = (n >= 300 && newBurst);
    bool timeout = ((now - g_firstHit) >= 90);        // 兜底：长时间没有安静窗口也强制注入
    if (!settled && !timeout) return;
    TryInjectOnThread(L);
}

static bool InstallLuaHook() {
    if (g_veneerInstalled.load()) return true;
    char libPath[512] = {0};
    void* target = ResolveInLoadedLib(TPL_TARGET_LIB, "xluaL_loadbuffer", libPath, sizeof(libPath));
    if (!target) { LOGW(TPL_LOG " resolve xluaL_loadbuffer fail"); return false; }

    g_origPcallk       = (lua_pcallk_t)       ResolveInLoadedLib(TPL_TARGET_LIB, "lua_pcallk", nullptr, 0);
    p_luaL_loadstring  = (luaL_loadstring_t)  ResolveInLoadedLib(TPL_TARGET_LIB, "luaL_loadstring", nullptr, 0);
    p_lua_setglobal    = (lua_setglobal_t)    ResolveInLoadedLib(TPL_TARGET_LIB, "lua_setglobal", nullptr, 0);
    p_lua_getglobal    = (lua_getglobal_t)    ResolveInLoadedLib(TPL_TARGET_LIB, "lua_getglobal", nullptr, 0);
    p_lua_type         = (lua_type_t)         ResolveInLoadedLib(TPL_TARGET_LIB, "lua_type", nullptr, 0);
    p_lua_pushboolean  = (lua_pushboolean_t)  ResolveInLoadedLib(TPL_TARGET_LIB, "lua_pushboolean", nullptr, 0);
    p_lua_pushinteger  = (lua_pushinteger_t)  ResolveInLoadedLib(TPL_TARGET_LIB, "lua_pushinteger", nullptr, 0);
    p_lua_pushcclosure = (lua_pushcclosure_t) ResolveInLoadedLib(TPL_TARGET_LIB, "lua_pushcclosure", nullptr, 0);
    p_lua_settop       = (lua_settop_t)       ResolveInLoadedLib(TPL_TARGET_LIB, "lua_settop", nullptr, 0);
    p_lua_tolstring    = (lua_tolstring_t)    ResolveInLoadedLib(TPL_TARGET_LIB, "lua_tolstring", nullptr, 0);
    p_lua_tointeger    = (lua_tointeger_t)    ResolveInLoadedLib(TPL_TARGET_LIB, "lua_tointeger", nullptr, 0);

    // 注意：不再依赖 lua_setglobal（游戏禁止新增全局变量），开关函数走 chunk 参数
    if (!g_origPcallk || !p_luaL_loadstring || !p_lua_pushboolean ||
        !p_lua_pushcclosure || !p_lua_getglobal || !p_lua_type) {
        LOGW(TPL_LOG " lua C API 不齐 pcall=%p loadstr=%p pushbool=%p",
             (void*) g_origPcallk, (void*) p_luaL_loadstring, (void*) p_lua_pushboolean);
        return false;
    }
    LOGI(TPL_LOG " xluaL_loadbuffer @%p (%s)", target, libPath);
    if (!InstallVeneer(target, (void*) VeneerHandler)) return false;
    g_veneerInstalled.store(true);
    LOGI(TPL_LOG " veneer hook ready");
    return true;
}

static std::atomic<int> g_hookTries{0};

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (g_anyHooked.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_anyHooked.load()) return;
    // veneer 是「注入载具」不是「功能钩子」：库一映射就要装。
    // 若等开关打开才装，战斗脚本已加载完、xluaL_loadbuffer 不再被调用 ⇒ 载荷永不注入。
    // 失败按 tick 节流(200ms)重试 60 次（12s）后熔断，避免 1/tick 刷屏。
    int t = ++g_hookTries;
    if (t > 60) {
        if (t == 61) LOGW(TPL_LOG " veneer 装钩连续失败 60 次，本次会话熔断（看上面的 W 行定位）");
        return;
    }
    if (InstallLuaHook()) g_anyHooked.store(true);
}

// ============================================================================
//  ⑧ 对外接口（ModEntry.h 注册表契约，签名不可改）
// ============================================================================
bool Lsxytly_TryInit(JavaVM* /*vm*/) {
    static bool s_preallocTried = false;
    if (!s_preallocTried) { s_preallocTried = true; EnsurePreallocVeneerPage(); }
    if (g_libReady.load()) return true;
    if (!isLibraryLoaded(TPL_TARGET_LIB)) return false;

    InstallFaultGuard();          // §④ 先装兜底，再装钩
    g_libReady.store(true);
    SyncHooks();                  // 已 ON 的开关立即装钩
    LOGI(TPL_LOG " libxlua ready");
    return true;
}

bool Lsxytly_IsReady() {
    return g_libReady.load();
}

void Lsxytly_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case LSXYTLY_FEAT_INV:     g_inv.store(enabled); break;
        case LSXYTLY_FEAT_KILL:     g_mul.store(enabled ? 1 : 0); break;
        case LSXYTLY_FEAT_KILLALL: g_killAll.store(enabled); break;
        case LSXYTLY_FEAT_NOCD:    g_noCd.store(enabled); break;
        default: break;
    }
    SyncHooks();
}

void Lsxytly_OnValueChanged(int featNum, int value) {
    if (featNum == LSXYTLY_FEAT_KILL) {
        g_mul.store(value != 0 ? 1 : 0);   // 秒杀开关：0/1
        SyncHooks();
        return;
    }
    if (featNum == LSXYTLY_FEAT_SPEED) {
        g_speedMul.store(value < 1 ? 1 : (value > 10 ? 10 : value));
    }
}

void Lsxytly_Tick(const bool* features, const int* values) {
    if (!features) return;

    g_inv.store(features[LSXYTLY_FEAT_INV]);
    // Toggle 的状态在 features[]，values[] 只对 Slider 有意义（Toggle 恒 0）——
    // 用 values 会每 tick 把 OnFeatureChanged 写进来的 1 覆盖成 0。
    g_mul.store(features[LSXYTLY_FEAT_KILL] ? 1 : 0);
    (void) values;
    g_killAll.store(features[LSXYTLY_FEAT_KILLALL]);
    // g_noCd 只由 OnFeatureChanged 写（featNum=4 不在 features[] 稳定位置，用它会冲掉开关值）

    // 兜底：库晚于首帧映射时，这里补一次
    if (!g_libReady.load() && isLibraryLoaded(TPL_TARGET_LIB)) {
        InstallFaultGuard();
        g_libReady.store(true);
        LOGI(TPL_LOG " libxlua ready (via Tick fallback)");
    }
    SyncHooks();

    // ★ 禁止在此触达 Lua（Tick 频率高且非 Lua 线程）：注入只在 lua_pcallk 钩子里做
}

void Lsxytly_ForceClear() {
    g_inv.store(false);
    g_mul.store(1);
    g_killAll.store(false);
    g_noCd.store(false);
    g_speedMul.store(1);
    g_reenter.store(false);
}
