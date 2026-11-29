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
#include <signal.h>   // §④ 致命信号兜底

#include "Dobby/dobby.h"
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
static std::atomic<bool> g_inv{false};       // 无敌
static std::atomic<bool> g_kill{false};      // 秒杀（hp 下降即判死）
static std::atomic<bool> g_killAll{false};   // 全屏秒杀（遍历全场存活怪判死）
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
typedef void (*lua_pushcclosure_t)(lua_State*, lua_CFunction, int);
typedef void (*lua_settop_t)(lua_State*, int);

static lua_pcallk_t       g_origPcallk       = nullptr;
static luaL_loadstring_t  p_luaL_loadstring  = nullptr;
static lua_setglobal_t    p_lua_setglobal    = nullptr;
static lua_getglobal_t    p_lua_getglobal    = nullptr;
static lua_type_t         p_lua_type         = nullptr;
static lua_pushboolean_t  p_lua_pushboolean  = nullptr;
static lua_pushcclosure_t p_lua_pushcclosure = nullptr;
static lua_settop_t       p_lua_settop       = nullptr;

static std::atomic<bool> g_injected{false};
static std::atomic<int>  g_pcallCount{0};
static thread_local bool t_injecting = false;

// 开关函数：LSX_SW() → (无敌, 秒杀, 全屏秒杀)，载荷按 sw[1..3] 读
static int LSX_SW(lua_State* L) {
    if (!p_lua_pushboolean) return 0;
    p_lua_pushboolean(L, g_inv.load()     ? 1 : 0);
    p_lua_pushboolean(L, g_kill.load()    ? 1 : 0);
    p_lua_pushboolean(L, g_killAll.load() ? 1 : 0);
    return 3;
}

// 载荷：语义与斌哥包一致（抓点文档 §5），开关位换成本作顺序
static const char* kLuaPayload =
R"LSX(
local GetSW = rawget(_G, 'LSX_SW')
local EM, EU
pcall(function() EM = CS.Lens.Gameplay.Modules.BigWorld.EntityManager end)
pcall(function() EU = CS.Lens.Gameplay.Modules.BigWorld.EntityUtility end)
if EM == nil then
  pcall(function() CS.UnityEngine.Debug.LogError('[LSX] EntityManager 取不到，功能不启动') end)
  return
end
local lastHp, lastKill = {}, {}
local function killIt(h, id, atkId)
  local now = os.clock()
  if lastKill[id] and now - lastKill[id] < 2 then return end
  lastKill[id] = now
  local ok = pcall(EU.KillAliveEntity, h, atkId)
  if not ok then pcall(EM.TriggerDead, id) end
end
local function tick()
  pcall(function()
    local sw = GetSW and GetSW() or nil
    local inv = sw and sw[1] or false
    local ms  = sw and sw[2] or false
    local all = sw and sw[3] or false
    if inv then
      if not EM.IsHeroIgnoreHurt then EM.SetHeroIgnoreHurt(true) end
    elseif EM.IsHeroIgnoreHurt then
      EM.SetHeroIgnoreHurt(false)
    end
    if not (ms or all) then return end
    local hero = EM.ControllingHeroEntity
    local he = hero and hero.entity
    if he == nil then return end
    local atkId = he.data.entityId
    local list = EM.GetAllMonsters()
    for i = 0, list.Count - 1 do
      local h = list[i]
      local e = h and h.entity
      if e ~= nil and e.isAlive then
        local id = e.data.entityId
        local hp = e.data.aliveProperty.hp
        local last = lastHp[id]
        lastHp[id] = hp
        if all then
          killIt(h, id, atkId)
        elseif ms and last ~= nil and hp < last then
          lastHp[id] = nil
          killIt(h, id, atkId)
        end
      end
    end
  end)
end
pcall(function() CS.UnityEngine.Debug.Log('[LSX] 载荷启动 EntityUtility=' .. tostring(EU ~= nil)) end)
Timer.repeated(0.1, tick)
)LSX";

// 就绪判据：游戏 Lua 全局 Timer 已存在（bootstrap 完成）—— 比固定延迟可靠
static bool LuaReady(lua_State* L) {
    if (!p_lua_getglobal || !p_lua_type || !p_lua_settop) return false;
    p_lua_getglobal(L, "Timer");
    int ty = p_lua_type(L, -1);
    p_lua_settop(L, -2);   // pop 掉刚压入的全局
    return ty == 5;        // LUA_TTABLE
}

static void TryInjectOnThread(lua_State* L) {
    if (t_injecting || g_injected.load() || !L) return;
    if (g_pcallCount.load() < 40) return;   // 先让加载期跑过去，避免 bootstrap 中途注入
    if (!LuaReady(L)) return;

    t_injecting = true;
    if (p_lua_pushcclosure && p_lua_setglobal) {
        p_lua_pushcclosure(L, LSX_SW, 0);
        p_lua_setglobal(L, "LSX_SW");
    }
    int rc = p_luaL_loadstring ? p_luaL_loadstring(L, kLuaPayload) : -1;
    if (rc == 0 && g_origPcallk) rc = g_origPcallk(L, 0, 0, 0, 0, nullptr);
    if (rc == 0) {
        g_injected.store(true);
        LOGI(TPL_LOG " lua payload injected (pcall=%d)", g_pcallCount.load());
    } else {
        g_pcallCount.store(0);              // 失败退避：攒够 40 次再试
        LOGW(TPL_LOG " lua inject failed rc=%d", rc);
    }
    t_injecting = false;
}

static intptr_t Hooked_lua_pcallk(lua_State* L, int nargs, int nresults, int errfunc,
                                  intptr_t ctx, void* k) {
    g_pcallCount.fetch_add(1);
    if (!t_injecting && !g_injected.load()) TryInjectOnThread(L);   // 就地在本 Lua 线程注入
    return g_origPcallk(L, nargs, nresults, errfunc, ctx, k);
}

// ============================================================================
//  ⑦ 装钩（按符号名 dlsym：libxlua 导出 lua_pcallk@0x23E1C size=472，≥ Dobby 16B 下限）
//     不用 FileOffToVa：雷电 houdini 下 libxlua 段是 r--p（无 x），按文件偏移找不到
// ============================================================================
static bool InstallLuaHook() {
    if (g_origPcallk) return true;
    void* h = dlopen("libxlua.so", RTLD_NOW | RTLD_NOLOAD);
    if (!h) h = dlopen("libxlua.so", RTLD_NOW);
    if (!h) { LOGW(TPL_LOG " dlopen libxlua.so fail"); return false; }

    p_luaL_loadstring  = (luaL_loadstring_t)  dlsym(h, "luaL_loadstring");
    p_lua_setglobal    = (lua_setglobal_t)    dlsym(h, "lua_setglobal");
    p_lua_getglobal    = (lua_getglobal_t)    dlsym(h, "lua_getglobal");
    p_lua_type         = (lua_type_t)         dlsym(h, "lua_type");
    p_lua_pushboolean  = (lua_pushboolean_t)  dlsym(h, "lua_pushboolean");
    p_lua_pushcclosure = (lua_pushcclosure_t) dlsym(h, "lua_pushcclosure");
    p_lua_settop       = (lua_settop_t)       dlsym(h, "lua_settop");

    void* fn = dlsym(h, "lua_pcallk");
    if (!fn) { LOGW(TPL_LOG " lua_pcallk 符号缺失"); return false; }
    if (!p_luaL_loadstring || !p_lua_pushboolean || !p_lua_pushcclosure || !p_lua_setglobal) {
        LOGW(TPL_LOG " lua C API 不齐 loadstring=%p pushbool=%p pushclosure=%p setglobal=%p",
             (void*)p_luaL_loadstring, (void*)p_lua_pushboolean,
             (void*)p_lua_pushcclosure, (void*)p_lua_setglobal);
        return false;
    }
    if (!DobbyHookGuarded("lua_pcallk", fn, (void*)Hooked_lua_pcallk, (void**)&g_origPcallk)) {
        LOGW(TPL_LOG " Dobby hook lua_pcallk 失败（houdini?）");
        return false;
    }
    g_anyHooked.store(true);
    LOGI(TPL_LOG " hooked lua_pcallk @%p orig=%p", fn, (void*)g_origPcallk);
    return true;
}

static bool AnyFeatureOn() { return g_inv.load() || g_kill.load() || g_killAll.load(); }

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!AnyFeatureOn()) return;          // 全关：不装钩，零痕迹
    if (g_anyHooked.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_anyHooked.load()) return;
    InstallLuaHook();
}

// ============================================================================
//  ⑧ 对外接口（ModEntry.h 注册表契约，签名不可改）
// ============================================================================
bool Lsxytly_TryInit(JavaVM* /*vm*/) {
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
        case LSXYTLY_FEAT_KILL:    g_kill.store(enabled); break;
        case LSXYTLY_FEAT_KILLALL: g_killAll.store(enabled); break;
        default: break;
    }
    SyncHooks();
}

void Lsxytly_OnValueChanged(int /*featNum*/, int /*value*/) {
}

void Lsxytly_Tick(const bool* features, const int* /*values*/) {
    if (!features) return;

    g_inv.store(features[LSXYTLY_FEAT_INV]);
    g_kill.store(features[LSXYTLY_FEAT_KILL]);
    g_killAll.store(features[LSXYTLY_FEAT_KILLALL]);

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
    g_kill.store(false);
    g_killAll.store(false);
    g_reenter.store(false);
}
