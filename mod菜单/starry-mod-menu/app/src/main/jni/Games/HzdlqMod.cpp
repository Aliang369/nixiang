// ============================================================================
//  黑子的篮球：街头对决 (com.dyyfgame.kuroko.cn 1.601.1608.0 / vc1608) — 游戏模块
//  game_id = hzdlq / tag = [Hzdlq] / 日志：adb logcat -s Mod_Menu
//
//  骨架：mod菜单/starry-mod-menu/scripts/new_game_mod.sh 生成（v3.1 防闪退设施原样保留：
//        懒装 / 双路径挂点 / RVA 漂移拒绝 / 幂等安装 / orig 必调 / reenter / 并发互斥 /
//        致命信号兜底 / 槽位熔断）。
//
//  ★ 本游戏两个挂点（前序侦察 + 本轮字节复核）——xLua 热更分派包住方法入口：
//    get_realCooldownTime 静态 RVA 0x34FE9A8 起的 22 条指令是 xLua 分派：
//        0x34FE9A8  stp x30,x21,[sp,#-0x20]!      ← Dobby 16B 窗口在这里
//        ...        ldr x8,[x27,#0x60+0x1c0]?/ ldrb w8,[x8,#0x6b]  (LUA_HOTFIX flag)
//        0x34FE9DC  ldr x8,[x21,#0x2a8]           ← PlayerSkillInputData.__Hotfix0_ 槽（.bss）
//        0x34FE9E0  ldr x8,[x8,#0x58]             ← MethodInfo.methodPointer
//        0x34FE9E8  cbz x0, +0x18                 ← 槽为空 ⇒ 走 AOT 体
//        0x34FE9FC  b    +0x1D0                   ← 槽非空 ⇒ 跳 xLua 解释器
//    真·AOT 函数体在 0x34FEA00：ldr w0,[x19,#0x1c] ; ret（读对象 +0x1c 的字段）。
//    ⇒ 挂「方法入口」是唯一能同时盖住 AOT 与热更解释两条路径的位置；
//      且 16 字节窗口内只有本函数自身的 stp（不是邻居方法入口），Dobby 可安全改写。
//
//  ★ 入口指纹（hook-rules §24：明文锚点 + 结构兜底，禁止单指纹无兜底）
//    主指纹 A（明文锚点）：装钩前读入口 16 字节，必须与 .so 文件同偏移字节逐字节相同。
//        .so 路径来自 il2cpp API 自解析的 libil2cpp.so 映射（/proc/self/maps + open），
//        **不用 base+RVA**；文件字节不符 = so 身份不符（热更换包/ABI 不符）⇒ 跳过并留日志。
//        ⚠ 不用 RVA 常量做锚点：PT_LOAD#2 的 0x4000 段差只对该段成立，写死偏移会在换段时静默错位。
//    兜底 B（结构特征，容忍 xLua 换版/无热更）：入口首两指令必须是 stp 开栈 + 保存寄存器，
//        且必须能定位到「真实现」——方法入口 0x80 字节内出现 `ldr wX,[xN,#imm]; ret` 形态的
//        单字段取值（正是 AOT 体）。命中记 BITFALLBACK 日志，不命中即跳过、只记日志。
//    两级都不中 ⇒ 绝不装钩（防热更导致错位崩溃）。
//
//  ★ 投篮命中必进（Toggle_投篮命中必进 / featNum=2）—— 落点与语义（本轮逐条反汇编确认）：
//    目标函数 StateHelper.CalShootRate（dump.cs L632588，RVA 0x35B0260，argc=8 static）。
//    落点 RVA 0x35B0B3C（文件偏移 0x35ACB3C）原文 c8 02 00 36 = `tbz w8, #0, 0x35B0B94`。
//    判定链（逐条核对）：
//        0x35B0B28  ldr w8,[sp,#0xbc]      ← goalRate（0..10000 定点，保底累积值），
//        0x35B0B2C  mov w9,#0x2710         ← 10000
//        0x35B0B30  cmp w8,w9
//        0x35B0B34  cset w8,lt             ← w8 = (goalRate < 10000)
//        0x35B0B38  orr w8,w25,w8          ← w25 = 另一个"必不进"条件（干扰/特殊判定）
//        0x35B0B3C  tbz w8,#0,0x35B0B94    ← w8==0（goalRate>=10000 且 w25==0）→ 走"进球"分支
//        ...
//        0x35B0B94  ... set_Item(dict,w28,0) ... blr x9 ... 0x35B0BD8 mov w29,#1   (GOAL)
//        0x35B0B40  ... dict[get_Item+w22]/Add ... 0x35B0C00 mov w29,wzr            (MISS)
//    返回值核证（0x35B1274..0x35B12B0 尾段）：
//        x0 = ((w23&0xff)<<8) | (x21&0xff) | (w20<<32) ; x1 = w22
//        调用方 0x34FB7CC 起：tst x0,#1 → 2/3 分；tbz w24,#8 → bit8(=w23=w29) 决定
//        set_ScorePoint(w22)（=进球） vs set_FakePoint(w22)+set_ScorePoint(0)（=不进）。
//    ⇒ 必进 = 让 w8==0，即把 0x35B0B3C 的 tbz 改成无条件 `b 0x35B0B94`（16 00 00 14）。
//    ⚠ 曾误改为 `mov w8,#1`（及任务书的 cset ne/e8 17 9f 1a）：w8!=0 → tbz 不跳 →
//       落入 0x35B0B40 → w29=wzr → set_ScorePoint(0) → 反而"必不进"。已按上述语义更正。
//    ⇒ 菜单开关 ON = 写入 `b 0x35B0B94`；OFF = 恢复原 `tbz`。两态都是 4 字节原子写。
//    可达性：活前驱 0x35B0B20 tbz → 0x35B0B28；全文件仅一处 bl 0x35B0260
//      （0x34FB7CC，在 PlayerFrame._initShootInfo 内）。
// ============================================================================

#include "HzdlqMod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include <mutex>      // §④ 装钩互斥
#include <setjmp.h>   // §④ sigsetjmp 保护区
#include <signal.h>   // §④ 致命信号兜底

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;

#define HZDLQ_LOG "[Hzdlq]"
#define HZDLQ_TARGET_LIB sec_lib_il2cpp()   // "libil2cpp.so"

// ============================================================================
//  ① 开关与 orig 指针
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_nocd{false};      // Toggle_无限技能无冷却
static std::atomic<bool> g_goal{false};      // Toggle_投篮命中必进
static std::atomic<bool> g_reenter{false};
static std::atomic<bool> g_degraded{false};  // 指纹/解析失败：本次会话不再重试

typedef bool (*GetIsReady_t)(void* self);
static GetIsReady_t g_origReady = nullptr;

// 实时统计（装机验证用：hit 计数证明挂点真的被调用）
static std::atomic<uint64_t> g_calls{0};
static std::atomic<uint64_t> g_zeroed{0};
static std::atomic<uint64_t> g_goalToggles{0};  // 必进站点改写次数
static std::atomic<int>      g_goalState{-1};   // -1=未装 0=原文 1=已改
static const uint64_t kLogEvery = 64;    // 每 64 次调用打一行，避免热路径刷屏

// ============================================================================
//  ② 目标身份（明文锚点 —— 不是混淆短名，也不是会被热更改写的 RVA）
// ============================================================================
static const char* const kTargetNs   = "";   // IL2CPP 全局命名空间（ClassFromName 用空串）
static const char* const kTargetCls  = "PlayerSkillInputData";
static const char* const kTargetMeth = "get_realCooldownTime";
static const int         kTargetArgc = 0;

// 无CD 真正的判定门（本轮静态链钉死）：
//   SkillManager.CanTriggerSkill(guid, skillid) RVA 0x350F1B0 -> GetSkillStatus() -> tail-call
//   SkillStatus.get_isReady() RVA 0x350F274 = (status(+0x34)==1) && !isForbiden(+0x38)
//   旧落点 PlayerSkillInputData.get_realCooldownTime 只是数据字段，不参与"能否放技能"判定，
//   因此 hook 它表现为"hit 计数暴涨但技能照常进 CD"（已实测）。
static const char* const kHookCls    = "SkillStatus";
static const char* const kHookMeth   = "get_isReady";
static const int         kHookArgc   = 0;

// 必进落点：不加锁的热路径判定，故 4 字节指令直接按 u32 读写。
//   kGoalOrig    = c8 02 00 36 -> `tbz w8, #0, 0x35B0B94`（原版）
//   kGoalPatched = 16 00 00 14 -> `b 0x35B0B94`（恒走进球分支）
static const uint32_t kGoalOrig    = 0x360002C8u;  // little-endian of c8 02 00 36
static const uint32_t kGoalPatched = 0x14000016u;  // little-endian of 16 00 00 14 (b +0x58)
static uint32_t* g_goalSite = nullptr;
static int g_goalResolveTries = 0;                // 站点定位重试计数（Tick 里递增）
static const int kGoalResolveMax = 5;             // 最多 5 次，失败即放弃本会话

// 必进站点的「同 .so 内相对定位」常量（全部是文件偏移差，不是运行时地址）：
//   get_realCooldownTime 入口 RVA 0x34FE9A8，首字 = fe 57 be a9 (stp x30,x21,[sp,#-0x20]!)
//   必进落点          RVA 0x35B0B3C，与入口相距 +0xB2194 = +729492
// 入口 → 落点的偏移差恒定（同一 .so 内），故不写死任何运行时地址；
// 落点末端再对 4 条指令做明文锚点校验，跨版本/换包即自动拒绝。
static const uint64_t kNoCdEntryHead   = 0xA9BE57FEu;  // entry 首字（明文锚点）
static const uint64_t kGoalSiteFromEntry = 729492u;    // 0xB2194u: 0x35B0B3C - 0x34FE9A8

// ============================================================================
//  ③ 安全助手（防闪退核心）
// ============================================================================
static bool OkPtr(void* p) { return p && Il2Cpp::IsValidHeapPtr(p); }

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

// ============================================================================
//  ④ 并发 + 致命信号兜底 + 槽位熔断（v3.1，来自疾风骑士 60.0.1 实战；原样保留）
// ============================================================================
static std::mutex g_installMutex;
static std::mutex g_guardMutex;

static thread_local sigjmp_buf            t_faultJmp;
static thread_local volatile sig_atomic_t t_inGuard    = 0;
static thread_local volatile sig_atomic_t t_faultDepth = 0;
static thread_local volatile int          t_faultSig   = 0;
static thread_local volatile void*        t_faultAddr  = nullptr;

static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;

static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::atomic<bool> g_guardArmed{false};
static bool g_lastFatal = false;

static void HzdlqFaultHandler(int sig, siginfo_t* si, void* /*uc*/) {
    if (t_inGuard) {
        if (++t_faultDepth > 4) {
            signal(sig, SIG_DFL);
            raise(sig);
            return;
        }
        t_faultSig  = sig;
        t_faultAddr = si ? si->si_addr : nullptr;
        siglongjmp(t_faultJmp, 1);
    }
    const struct sigaction* old = (sig == SIGSEGV) ? &g_oldSegv
                               : (sig == SIGBUS)  ? &g_oldBus
                                                  : &g_oldIll;
    if (old->sa_sigaction && old->sa_sigaction != HzdlqFaultHandler) {
        old->sa_sigaction(sig, si, nullptr);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void ArmFaultGuardForThread() {
    if (t_altStackSet) return;
    t_altStackSet = true;
    stack_t ss;
    std::memset(&ss, 0, sizeof(ss));
    ss.ss_sp    = t_altStack;
    ss.ss_size  = sizeof(t_altStack);
    ss.ss_flags = 0;
    if (sigaltstack(&ss, nullptr) != 0) {
        LOGW(HZDLQ_LOG " sigaltstack failed — 兜底降级为无备用栈");
    }
}

static void InstallFaultGuard() {
    if (g_guardArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_guardMutex);
    if (g_guardArmed.load()) return;

    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = HzdlqFaultHandler;
    sa.sa_flags     = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);

    sigaction(SIGSEGV, &sa, &g_oldSegv);
    sigaction(SIGBUS,  &sa, &g_oldBus);
    sigaction(SIGILL,  &sa, &g_oldIll);

    g_guardArmed.store(true);
    LOGI(HZDLQ_LOG " fault guard armed (SIGSEGV/SIGBUS/SIGILL, altstack=%zu)",
         sizeof(t_altStack));
}

static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        int rc = DobbyHook(target, hook, orig);
        t_inGuard = 0;
        if (rc != 0) {
            LOGW(HZDLQ_LOG " %s dobby fail rc=%d", tag, rc);
            return false;
        }
        return true;
    }
    t_inGuard = 0;
    g_lastFatal = true;
    LOGW(HZDLQ_LOG " %s dobby SIG(%d) @%p — 槽位熔断，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    if (orig) *orig = nullptr;
    return false;
}

static bool ReadGuarded(const char* tag, const void* p, void* out, size_t len) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        std::memcpy(out, p, len);
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    LOGW(HZDLQ_LOG " %s read SIG(%d) @%p — 跳过该槽位",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

static bool ReadU32Guarded(const char* tag, const void* p, uint32_t* out) {
    return ReadGuarded(tag, p, out, sizeof(*out));
}

static const int kSlotsMax = 64;
static bool g_slotDead[kSlotsMax];
static std::atomic<int> g_installedCount{0};
// ============================================================================
//  ⑤ 入口指纹 A：明文锚点 —— 内存入口 16 字节 == .so 文件同偏移字节
//     .so 路径由 /proc/self/maps 取（该 so 的首个映射），偏移由内存地址反推，
//     全程不出现 RVA 常量；文件内容与运行镜像不一致即视为身份不符 ⇒ 跳过。
// ============================================================================
class LibFileProbe {
public:
    bool Open(const char* lib) {
        if (fd_ >= 0) return true;
        char path[512];
        if (!FindMapPath(lib, path, sizeof(path))) {
            LOGW(HZDLQ_LOG " bitprobe: no mapping for %s", lib);
            return false;
        }
        fd_ = ::open(path, O_RDONLY | O_CLOEXEC);
        if (fd_ < 0) {
            LOGW(HZDLQ_LOG " bitprobe: open %s failed", path);
            return false;
        }
        struct stat st;
        if (::fstat(fd_, &st) != 0 || st.st_size <= 0) {
            LOGW(HZDLQ_LOG " bitprobe: stat %s failed", path);
            ::close(fd_); fd_ = -1;
            return false;
        }
        size_ = static_cast<uint64_t>(st.st_size);
        std::snprintf(path_, sizeof(path_), "%s", path);
        return true;
    }

    // 从内存地址取出与文件同偏移的 len 字节；返回是否读成功
    bool ReadFileAt(void* mem, void* out, size_t len) {
        if (fd_ < 0) return false;
        uint64_t segStart = 0, segEnd = 0, segOff = 0;
        const char* hp = reinterpret_cast<const char*>(mem);
        if (!FindSegment(hp, segStart, segEnd, segOff)) return false;
        const uint64_t va = reinterpret_cast<uint64_t>(mem);
        if (va + len > segEnd) return false;                 // 跨段：不用它做锚点
        const uint64_t fileOff = segOff + (va - segStart);
        if (fileOff + len > size_) return false;
        if (::lseek(fd_, static_cast<off_t>(fileOff), SEEK_SET) < 0) return false;
        return ::read(fd_, out, len) == static_cast<ssize_t>(len);
    }

    // 内存地址 -> 文件偏移（同段内线性）；失败返回 false
    bool FileOffsetOf(void* mem, uint64_t* out) {
        if (fd_ < 0) return false;
        uint64_t segStart = 0, segEnd = 0, segOff = 0;
        const char* hp = reinterpret_cast<const char*>(mem);
        if (!FindSegment(hp, segStart, segEnd, segOff)) return false;
        const uint64_t va = reinterpret_cast<uint64_t>(mem);
        if (va < segStart || va >= segEnd) return false;
        *out = segOff + (va - segStart);
        return true;
    }

    const char* path() const { return path_; }

private:
    static bool FindMapPath(const char* lib, char* out, size_t cap) {
        FILE* fp = std::fopen("/proc/self/maps", "r");
        if (!fp) return false;
        char line[768];
        bool ok = false;
        while (std::fgets(line, sizeof(line), fp)) {
            if (!std::strstr(line, lib) || !std::strstr(line, ".so")) continue;
            uintptr_t s = 0, e = 0, o = 0;
            char perm[8] = {};
            if (std::sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &o) != 4) continue;
            if (o != 0) continue;                       // 只取文件起始映射（off=0）
            const char* p = std::strchr(line, '/');
            if (!p) continue;
            std::snprintf(out, cap, "%s", p);
            char* nl = std::strchr(out, '\n');
            if (nl) *nl = '\0';
            ok = true;
            break;
        }
        std::fclose(fp);
        return ok;
    }

    bool FindSegment(const char* mem, uint64_t& s, uint64_t& e, uint64_t& o) {
        FILE* fp = std::fopen("/proc/self/maps", "r");
        if (!fp) return false;
        const uint64_t va = reinterpret_cast<uint64_t>(mem);
        char line[768];
        bool ok = false;
        while (std::fgets(line, sizeof(line), fp)) {
            if (!std::strstr(line, path_)) continue;
            uintptr_t ls = 0, le = 0, lo = 0;
            char perm2[8] = {};
            if (std::sscanf(line, "%lx-%lx %7s %lx", &ls, &le, perm2, &lo) != 4) continue;
            if (va >= ls && va < le) {
                s = ls; e = le; o = lo;
                ok = true;
                break;
            }
        }
        std::fclose(fp);
        return ok;
    }

    int      fd_ = -1;
    uint64_t size_ = 0;
    char     path_[512] = {};
};

static LibFileProbe g_probe;

// 指纹 A：入口 16 字节与文件同偏移逐字节一致（含「文件里不是野指令」的结构兜底）
static bool FingerprintAnchorMatches(const char* tag, void* entry) {
    if (!g_probe.Open(HZDLQ_TARGET_LIB)) return false;

    uint32_t live[4] = {};
    if (!ReadGuarded(tag, entry, live, sizeof(live))) return false;

    uint32_t file[4] = {};
    if (!g_probe.ReadFileAt(entry, file, sizeof(file))) {
        LOGW(HZDLQ_LOG " %s bitprobe: 文件偏移不可达，跳过明文锚点", tag);
        return false;
    }

    if (std::memcmp(live, file, sizeof(live)) == 0 &&
        live[0] != 0u && live[0] != 0xFFFFFFFFu) {
        LOGI(HZDLQ_LOG " %s bitanchor OK file=%s [%08X %08X %08X %08X]",
             tag, g_probe.path(), live[0], live[1], live[2], live[3]);
        return true;
    }
    LOGW(HZDLQ_LOG " %s bitanchor MISMATCH live=[%08X %08X] file=[%08X %08X] — 镜像与 .so 不同（热更/换包）",
         tag, live[0], live[1], file[0], file[1]);
    return false;
}

// 指纹 A'：任意内存地址的明文锚点（必进站点用；站点不在函数入口，语义同上）
static bool FingerprintAnchorMatchesAt(const char* tag, void* site, const uint32_t* expect, int n) {
    if (!g_probe.Open(HZDLQ_TARGET_LIB)) return false;
    uint32_t live[4] = {};
    if (n < 1) n = 1;
    if (n > 4) n = 4;
    if (!ReadGuarded(tag, site, live, sizeof(uint32_t) * (size_t)n)) return false;
    uint32_t file[4] = {};
    if (!g_probe.ReadFileAt(site, file, sizeof(uint32_t) * (size_t)n)) {
        LOGW(HZDLQ_LOG " %s bitprobe: 文件偏移不可达，跳过明文锚点", tag);
        return false;
    }
    if (std::memcmp(live, file, sizeof(uint32_t) * (size_t)n) != 0) {
        LOGW(HZDLQ_LOG " %s bitanchor MISMATCH live=[%08X] file=[%08X] — 镜像与 .so 不同",
             tag, live[0], file[0]);
        return false;
    }
    if (std::memcmp(live, expect, sizeof(uint32_t) * (size_t)n) != 0) {
        LOGW(HZDLQ_LOG " %s bitanchor 字节与原版不符（换版本？）got=[%08X %08X %08X %08X] want[0]=%08X — 拒绝改写",
             tag, live[0], live[1], live[2], live[3], expect[0]);
        return false;
    }
    LOGI(HZDLQ_LOG " %s bitanchor OK [%08X %08X %08X %08X] @%p",
         tag, live[0], live[1], live[2], live[3], site);
    return true;
}

// ============================================================================
//  ⑥ 入口指纹 B：结构兜底（明文锚点不中时的第二级，hook-rules §24「双指纹 + 留痕」）
//     判据全部来自 arm64 指令编码，不依赖任何会被换版改掉的短名：
//       B1 入口 16 字节窗口内不得出现「其它方法入口」特征（adr/adrp 取返回地址、br/blr 尾跳）
//       B2 首指令必须是存返回地址的开栈形态 stp x30, …
//       B3 入口 0x80 字节内存在 `ldr wX,[xN,#imm]; ret` 的单字段取值（真实现体的形态）
//     B1 命中「窗口里有外来入口」⇒ 直接拒绝（Dobby 会把邻居入口写成野指令，§1 铁律）。
// ============================================================================
static inline uint32_t Rd(uint32_t in)  { return in & 0x1Fu; }
static inline uint32_t Rn(uint32_t in)  { return (in >> 5) & 0x1Fu; }
static inline uint32_t Rt(uint32_t in)  { return in & 0x1Fu; }

static bool IsStpPreIndexSp(uint32_t in) {
    // stp Rt, Rt2, [sp, #-imm]!  (64-bit, pre-index)  —— 存 x30 的开栈
    return (in & 0x7FC00000u) == 0x29800000u;
}

static bool IsStpX30Sp(uint32_t in) {
    if (!IsStpPreIndexSp(in)) return false;
    return Rt(in) == 30 || ((in >> 10) & 0x1Fu) == 30;
}

static bool IsForeignEntryMarker(uint32_t in) {
    if ((in & 0x9F000000u) == 0x90000000u) return true;   // adrp
    if ((in & 0x9F00001Fu) == 0x10000000u) return true;   // adr
    if ((in & 0xFFFFFC1Fu) == 0xD61F0000u) return true;   // br/blr xN
    return false;
}

// ldr wd, [xn, #imm]  (32-bit 无符号偏移，imm12*4)
static bool IsLdrWUimm(uint32_t in, uint32_t* immOut) {
    if ((in & 0xFFC00000u) != 0xB9400000u) return false;
    if (immOut) *immOut = ((in >> 10) & 0xFFFu) * 4u;
    return true;
}

static bool IsRet(uint32_t in) { return (in & 0xFFFFFC1Fu) == 0xD65F0000u; }

// 在 [entry, entry+0x80) 里找 `ldr wX,[xN,#imm]; ret` —— 真实现（AOT 体）的形态
static void* LocateRealBody(void* entry) {
    uint32_t win[34] = {};
    if (!ReadGuarded("realbody", entry, win, sizeof(win))) return nullptr;
    for (int i = 0; i + 1 < 34; ++i) {
        uint32_t imm = 0;
        if (IsLdrWUimm(win[i], &imm) && IsRet(win[i + 1])) {
            return reinterpret_cast<uint8_t*>(entry) + i * 4;
        }
    }
    return nullptr;
}

static bool FingerprintStructure(const char* tag, void* entry) {
    uint32_t head[4] = {};
    if (!ReadGuarded(tag, entry, head, sizeof(head))) return false;

    for (int i = 0; i < 4; ++i) {
        // 第 0 条允许是 brk/udf 形态的占位？不允许；四条里出现取址/尾跳即视为外来入口
        if (IsForeignEntryMarker(head[i])) {
            LOGW(HZDLQ_LOG " %s bitstruct REJECT: 16B 窗口第 %d 条是外来方法入口 (%08X)",
                 tag, i, head[i]);
            return false;
        }
    }
    if (!IsStpX30Sp(head[0])) {
        LOGW(HZDLQ_LOG " %s bitstruct REJECT: 首指令不是 stp x30 开栈 (%08X)", tag, head[0]);
        return false;
    }

    void* body = LocateRealBody(entry);
    if (!body) {
        LOGW(HZDLQ_LOG " %s bitstruct REJECT: 0x80 内找不到 ldr w,[xn,#imm];ret 真实现", tag);
        return false;
    }
    uint32_t b0 = 0, b1 = 0;
    if (!ReadU32Guarded(tag, body, &b0) || !ReadU32Guarded(tag, reinterpret_cast<uint8_t*>(body) + 4, &b1)) {
        return false;
    }
    LOGI(HZDLQ_LOG " %s bitstruct OK realbody=%p(+0x%llX) [%08X %08X]",
         tag, body, (unsigned long long)(reinterpret_cast<uint8_t*>(body) - reinterpret_cast<uint8_t*>(entry)),
         b0, b1);
    return true;
}

static void ApplyGoalPatch(bool on);   // 前置声明（定义在站点改写段）

typedef int32_t (*GetInt_t)(void* self);
static GetInt_t g_origEnergyNum = nullptr;

// ---- 必进「只对己方」：按球权切换站点字节（只在球权变化时写，不在出手热路径写）----
//   SkillStatus.player @+0x10 -> ModelPlayer
//   ModelPlayer.modelMatch @+0x280 -> ModelMatch
//   ModelMatch.SelfTeamId @+0x110 / ModelBall @+0x88
//   ModelBall.currBallFrame @+0x38 -> BallFrame.owner @+0x70 -> ModelPlayer._teamId @+0x2CC
static std::atomic<void*> g_modelMatch{nullptr};
static std::atomic<int>   g_possessSelf{-1};   // -1 未知 / 0 敌方 / 1 己方

static bool ComputeSelfPossession() {
    void* mm = g_modelMatch.load(std::memory_order_relaxed);
    if (!OkPtr(mm)) return true;                  // 未知：保持开启（功能优先）
    const int32_t selfTeam = *reinterpret_cast<int32_t*>(
        reinterpret_cast<uint8_t*>(mm) + 0x110);
    void* ball = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(mm) + 0x88);
    if (!OkPtr(ball)) return true;
    void* bf = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(ball) + 0x38);
    if (!OkPtr(bf)) return true;
    void* owner = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(bf) + 0x70);
    if (!OkPtr(owner)) return true;               // 传球/无人持球：保持开启
    const int32_t ownerTeam = *reinterpret_cast<int32_t*>(
        reinterpret_cast<uint8_t*>(owner) + 0x2CC);
    return ownerTeam == selfTeam;
}

// 大招 = 能力条累积（进球涨进度）：ON 时让能量恒满（返回最大值），不碰任何计时器
static int32_t Hooked_GetEnergyNum(void* self) {
    if (g_nocd.load(std::memory_order_relaxed)) return 0x3FFFFFFF;
    return g_origEnergyNum ? g_origEnergyNum(self) : 0;
}

// ---- hook 体：开关 ON → SkillStatus 恒 ready（开关 OFF → 原样转发 orig）----
static bool Hooked_GetIsReady(void* self) {
    g_calls.fetch_add(1, std::memory_order_relaxed);
    // 顺带捕获 ModelMatch（用于必进的己方判定），并按球权刷新站点字节
    if (OkPtr(self)) {
        void* player = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(self) + 0x10);
        if (OkPtr(player)) {
            void* mm = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(player) + 0x280);
            if (OkPtr(mm)) g_modelMatch.store(mm, std::memory_order_relaxed);
        }
    }
    if (g_goalSite && g_goal.load(std::memory_order_relaxed)) {
        ApplyGoalPatch(ComputeSelfPossession());
    }
    if (g_nocd.load(std::memory_order_relaxed) && !g_reenter.exchange(true)) {
        const uint64_t n = g_calls.load(std::memory_order_relaxed);
        const uint64_t z = g_zeroed.fetch_add(1, std::memory_order_relaxed) + 1;
        if ((n % kLogEvery) == 1) {
            LOGI(HZDLQ_LOG " get_isReady hit=%llu forced=%llu → true",
                 (unsigned long long)n, (unsigned long long)z);
        }
        g_reenter.store(false);
        return true;
    }
    g_reenter.store(false);
    if (!g_origReady) return false;   // 防御性回退（orig 装成功才发布，正常不可达）
    return g_origReady(self);
}
// ---- 必进落点：ON = b 0x35B0B94（进球分支）/ OFF = 恢复 tbz w8,#0（原版判定）----
static bool MakeExecWritable(void* addr, size_t len) {
    const uintptr_t page = reinterpret_cast<uintptr_t>(addr) & ~static_cast<uintptr_t>(0xFFF);
    const uintptr_t end  = reinterpret_cast<uintptr_t>(addr) + len;
    const size_t span = static_cast<size_t>(end - page);
    // 只加写、不改执行：避免 W^X 违规；失败再退到 RWX（雷电 houdini 转译页通常需 RWX）
    if (mprotect(reinterpret_cast<void*>(page), span, PROT_READ | PROT_WRITE | PROT_EXEC) == 0)
        return true;
    return mprotect(reinterpret_cast<void*>(page), span, PROT_READ | PROT_WRITE) == 0;
}

// 原子写指令字 + 清 icache（arm64 I/D cache 非一致，必须 __builtin___clear_cache）
static bool WriteInsnGuarded(const char* tag, uint32_t* site, uint32_t insn) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        if (!MakeExecWritable(site, sizeof(uint32_t))) {
            t_inGuard = 0;
            LOGW(HZDLQ_LOG " %s mprotect RWX fail @%p — 保持原状", tag, (void*)site);
            return false;
        }
        __atomic_store_n(site, insn, __ATOMIC_SEQ_CST);
        __builtin___clear_cache(reinterpret_cast<char*>(site),
                                reinterpret_cast<char*>(site) + sizeof(uint32_t));
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    g_lastFatal = true;
    LOGW(HZDLQ_LOG " %s write SIG(%d) @%p — 槽位熔断，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

// 把开关落到站点（幂等：状态未变不写）
static void ApplyGoalPatch(bool on) {
    uint32_t* site = g_goalSite;
    if (!site) return;
    const int want = on ? 1 : 0;
    if (g_goalState.load(std::memory_order_relaxed) == want) return;

    uint32_t cur = 0;
    if (!ReadU32Guarded("goal_site", site, &cur)) return;
    // 只在「原版」与「已改」两态之间切换；其它值 = 被第三方改写/版本不符 ⇒ 不动
    if (cur != kGoalOrig && cur != kGoalPatched) {
        LOGW(HZDLQ_LOG " goal_site 现字节 %08X 既非原版也非改写态 — 拒绝切换（防误伤）", cur);
        return;
    }
    const uint32_t target = on ? kGoalPatched : kGoalOrig;
    if (cur == target) { g_goalState.store(want); return; }

    if (WriteInsnGuarded("goal_site", site, target)) {
        g_goalState.store(want);
        const uint64_t n = g_goalToggles.fetch_add(1) + 1;
        LOGI(HZDLQ_LOG " 投篮命中必进 = %s（站点 %08X -> %08X, 第 %llu 次切换）",
             on ? "ON(恒必进)" : "OFF(恢复原判定)", cur, target, (unsigned long long)n);
    }
}

// ============================================================================
//  ⑦ 按名解析 + 装钩（无CD 走方法入口 hook；必进走站点指令改写）
//     ★ 两者都不写死「运行时地址」：无CD 由运行时回填方法指针，必进站点由
//       「同 .so 内 get_realCooldownTime AOT 体指针 + 文件偏移差」反推，见 InstallGoalPatch。
// ============================================================================
static bool EnsureApi() {
    if (GetApi().ready) return true;
    if (!isLibraryLoaded(HZDLQ_TARGET_LIB)) return false;
    return GetApi().Load(HZDLQ_TARGET_LIB);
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

static void* ResolveMethod(const char* cls, const char* meth, int argc) {
    void* k = FindClassNs(kTargetNs, cls);
    if (!k) k = GetApi().FindClassByShortName(cls);
    if (!k) {
        LOGW(HZDLQ_LOG " class miss %s", cls);
        return nullptr;
    }
    void* mi = GetApi().GetMethod(k, meth, argc);
    if (!mi) {
        LOGW(HZDLQ_LOG " method miss %s.%s(argc=%d)", cls, meth, argc);
        return nullptr;
    }
    return mi;
}

static bool InstallEnergyHook();   // 前置声明（定义在 InstallNoCdHook 之后）
static void ApplyGoalPatch(bool on);   // 前置声明（定义在站点改写段）

static bool InstallNoCdHook() {
    const char* tag = "SkillStatus.get_isReady";
    if (g_origReady) return true;                    // 幂等
    if (!EnsureApi()) {
        LOGW(HZDLQ_LOG " %s api not ready — will retry via Tick", tag);
        return false;
    }

    void* mi = ResolveMethod(kHookCls, kHookMeth, kHookArgc);
    if (!mi) {
        LOGW(HZDLQ_LOG " %s — degrade", tag);
        return false;
    }
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) {
        LOGW(HZDLQ_LOG " bad method ptr %s.%s (%p)", kHookCls, kHookMeth, fn);
        return false;
    }
    LOGI(HZDLQ_LOG " resolved %s.%s argc=%d method=%p entry=%p",
         kHookCls, kHookMeth, kHookArgc, mi, fn);

    if (!Il2Cpp::IsExecutableRange(reinterpret_cast<uintptr_t>(fn), 16)) {
        LOGW(HZDLQ_LOG " %s entry %p not executable — 跳过（热更/标记值地址）", tag, fn);
        return false;
    }

    const bool anchorOk = FingerprintAnchorMatches(tag, fn);
    if (!anchorOk && !FingerprintStructure(tag, fn)) {
        LOGW(HZDLQ_LOG " %s 指纹两级全不中 — 拒绝装钩（防热更错位崩溃）", tag);
        return false;
    }
    if (!anchorOk) LOGW(HZDLQ_LOG " %s 走结构兜底指纹（明文锚点未中），已记日志", tag);

    if (!DobbyHookGuarded(tag, fn, reinterpret_cast<void*>(&Hooked_GetIsReady),
                         reinterpret_cast<void**>(&g_origReady))) {
        LOGW(HZDLQ_LOG " %s dobby hook failed — 游戏继续（冷却按原逻辑）", tag);
        g_origReady = nullptr;
        return false;
    }
    LOGI(HZDLQ_LOG " %s HOOKED orig=%p", tag, reinterpret_cast<void*>(g_origReady));
    InstallEnergyHook();
    return true;
}

// 大招能量恒满的 hook 安装（功能本体，不是探针）
static bool InstallEnergyHook() {
    const char* tag = "SkillStatus.get_CurrentEnergyNum";
    if (g_origEnergyNum) return true;               // 幂等
    void* mi = ResolveMethod("SkillStatus", "get_CurrentEnergyNum", 0);
    if (!mi) { LOGW(HZDLQ_LOG " %s 解析失败", tag); return false; }
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn) || !Il2Cpp::IsExecutableRange(reinterpret_cast<uintptr_t>(fn), 16)) {
        LOGW(HZDLQ_LOG " %s 入口不可用 (%p)", tag, fn); return false;
    }
    if (!DobbyHookGuarded(tag, fn, reinterpret_cast<void*>(&Hooked_GetEnergyNum),
                         reinterpret_cast<void**>(&g_origEnergyNum))) {
        LOGW(HZDLQ_LOG " %s hook 失败 — 大招按原逻辑", tag);
        g_origEnergyNum = nullptr;
        return false;
    }
    LOGI(HZDLQ_LOG " %s HOOKED orig=%p", tag, reinterpret_cast<void*>(g_origEnergyNum));
    return true;
}

// 必进站点定位：用 get_realCooldownTime 方法指针做「同 .so 内相对定位」锚，
// 由两处的**文件偏移差**推出站点，再对站点做明文锚点（原版 4 字节）校验。
//   entry RVA 0x34FE9A8 / AOT 体 RVA 0x34FEA00（LocateRealBody 实测 +0x58）
//   site  RVA 0x35B0B3C ⇒ 相对入口 +0xB2194（相对 AOT 体 +0xB213C）
// 全部以文件偏移表达 ⇒ 与运行时加载基址/PT_LOAD 段差无关，也不写死运行时地址。
static bool InstallGoalPatch() {
    const char* tag = "goal_site";
    if (g_goalSite) return true;                     // 幂等
    if (!EnsureApi()) return false;

    // ⚠ 不能再用 LocateRealBody(entry) 取 AOT 体：入口可能已被无CD 的 Dobby hook 改写，
    //   那段「ldr w0,[x19,#0x1c]; ret」已经不在原位，结构扫描会找不到。
    //   ⇒ 锚点改为「入口 16 字节与 .so 文件同偏移一致」（明文锚点，天然不受 hook 影响），
    //     再由入口到站点的固定文件偏移差推出站点，最后对站点做 4 条指令的明文锚点校验。
    //     全部以文件偏移表达，与运行时基址/PT_LOAD 段差无关。
    void* mi = ResolveMethod(kTargetCls, kTargetMeth, kTargetArgc);
    if (!mi) return false;
    void* entry = *reinterpret_cast<void**>(mi);
    if (!OkPtr(entry) || !Il2Cpp::IsExecutableRange(reinterpret_cast<uintptr_t>(entry), 16)) {
        LOGW(HZDLQ_LOG " %s 无CD 入口不可用，必进站点暂缓", tag);
        return false;
    }
    if (!g_probe.Open(HZDLQ_TARGET_LIB)) {
        LOGW(HZDLQ_LOG " %s bitprobe 不可用", tag);
        return false;
    }
    // 入口明文锚点（原版 4 条；hook 改的是入口，所以这里必须在装钩**之前**或对文件比对）
    uint32_t fileEntry[4] = {};
    if (!g_probe.ReadFileAt(entry, fileEntry, sizeof(fileEntry))) {
        LOGW(HZDLQ_LOG " %s 入口文件字节不可达", tag);
        return false;
    }
    if (fileEntry[0] != kNoCdEntryHead) {
        LOGW(HZDLQ_LOG " %s 入口文件首字 %08X != 期望 %08X — 拒绝定位站点（换版本/换包）",
             tag, fileEntry[0], kNoCdEntryHead);
        return false;
    }
    void* site = reinterpret_cast<uint8_t*>(entry) + kGoalSiteFromEntry;
    const uint32_t expect[4] = { kGoalOrig, 0xB001A488u, 0xF9402908u, 0xAA1D03E0u };
    if (!FingerprintAnchorMatchesAt(tag, site, expect, 4)) return false;

    g_goalSite = reinterpret_cast<uint32_t*>(site);
    g_goalState.store(0);
    LOGI(HZDLQ_LOG " goal_site RESOLVED @%p（entry=%p 偏移差 0x%llX）— 当前原版，开关 ON 才改写",
         site, entry, (unsigned long long)kGoalSiteFromEntry);
    return true;
}

// ============================================================================
//  ⑧ 分组安装 + 懒装（开关关 = 0 hook；必进只在开关 ON 时才改写站点）
// ============================================================================
static int InstallAll() {
    if (g_slotDead[0]) return 0;
    g_lastFatal = false;
    int ok = InstallNoCdHook() ? 1 : 0;
    if (!ok && g_lastFatal) {
        g_slotDead[0] = true;
        LOGW(HZDLQ_LOG " slot[0] SkillStatus.get_isReady 已熔断（装钩期致命信号），本次会话不再重试");
    }
    LOGI(HZDLQ_LOG " install pass: ok=%d dead=%d/1", ok, ok ? 0 : 1);
    if (ok > 0) g_anyHooked.store(true);
    return ok;
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (g_degraded.load()) return;
    if (!g_nocd.load() && !g_goal.load()) return;   // 两开关都关：不装、也不卸载

    std::lock_guard<std::mutex> lk(g_installMutex);
    // 无CD：装了就不再重复装（卸载需要重启进程，本模块不做）
    if (g_nocd.load() && g_installedCount.load() < 1) {
        g_installedCount.store(InstallAll());
    }
    // 必进：站点定位成功后按当前开关落一次（幂等）
    // 定位失败最多重试 kGoalResolveMax 次（Tick 200ms 一次，避免刷屏与无用重扫）
    if (g_goal.load() && !g_goalSite && g_goalResolveTries < kGoalResolveMax) {
        ++g_goalResolveTries;
        if (InstallGoalPatch()) {
            ApplyGoalPatch(true);
        } else if (g_goalResolveTries == kGoalResolveMax) {
            LOGW(HZDLQ_LOG " goal_site 定位 %d 次仍失败 — 本会话放弃（必进开关不生效，其余功能不受影响）",
                 g_goalResolveTries);
        }
    }
}

// ============================================================================
//  ⑨ 对外接口（ModEntry.h 注册表契约，签名不可改）
// ============================================================================
bool Hzdlq_TryInit(JavaVM* /*vm*/) {
    if (g_libReady.load()) return true;
    if (!isLibraryLoaded(HZDLQ_TARGET_LIB)) return false;

    InstallFaultGuard();
    g_libReady.store(true);
    SyncHooks();
    LOGI(HZDLQ_LOG " lib ready (by-name, lazy hooks, target=%s)", HZDLQ_TARGET_LIB);
    return true;
}

bool Hzdlq_IsReady() {
    return g_libReady.load();
}

void Hzdlq_OnFeatureChanged(int featNum, bool enabled) {
    if (featNum == HZDLQ_FEAT_NOCD) g_nocd.store(enabled);
    else if (featNum == HZDLQ_FEAT_GOAL) g_goal.store(enabled);
    LOGI(HZDLQ_LOG " feature %d = %s", featNum, enabled ? "ON" : "OFF");
    SyncHooks();
    if (featNum == HZDLQ_FEAT_GOAL && g_goalSite) ApplyGoalPatch(enabled);
}

void Hzdlq_OnValueChanged(int /*featNum*/, int /*value*/) {
    // 本模块无滑块/下拉
}

void Hzdlq_Tick(const bool* features, const int* /*values*/) {
    if (!features) return;

    g_nocd.store(features[HZDLQ_FEAT_NOCD]);
    g_goal.store(features[HZDLQ_FEAT_GOAL]);

    if (!g_libReady.load() && isLibraryLoaded(HZDLQ_TARGET_LIB)) {
        InstallFaultGuard();
        g_libReady.store(true);
        LOGI(HZDLQ_LOG " lib ready (via Tick fallback)");
    }
    SyncHooks();

    // Tick 兜底：菜单状态与站点字节若不一致（异步开关/状态回放），这里补齐
    if (g_goalSite) {
        bool on = g_goal.load();
        if (on) {
            const bool self = ComputeSelfPossession();
            g_possessSelf.store(self ? 1 : 0, std::memory_order_relaxed);
            on = self;
        }
        ApplyGoalPatch(on);
    }

    if (g_anyHooked.load()) {
        const uint64_t c = g_calls.load(std::memory_order_relaxed);
        if (c > 0 && (c % (kLogEvery * 16)) == 0) {
            LOGI(HZDLQ_LOG " calls=%llu zeroed=%llu nocd=%d goal=%d site=%08X",
                 (unsigned long long)c, (unsigned long long)g_zeroed.load(std::memory_order_relaxed),
                 g_nocd.load() ? 1 : 0, g_goalState.load(),
                 g_goalSite ? *reinterpret_cast<volatile uint32_t*>(g_goalSite) : 0u);
        }
    }
}

void Hzdlq_ForceClear() {
    g_nocd.store(false);
    g_goal.store(false);
    g_reenter.store(false);
}
