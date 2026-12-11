// ============================================================================
//  二重螺旋（Duet Night Abyss）1.8.223.1 / com.hero.dna.gf / TapTap 渠道
//  星光菜单游戏模块（modern 注册表，tag=Ezlx / game_id=ezlx）
//
//  引擎：UE4，libUE4.so 未剥离（sha256 6178979a…，440,600,408 B）
//  挂点来源：10_docs/二重陀螺/斌哥改包抓点.md §9（符号 + vtable/伤害事件表 + 字段读写链反推）
//
//  6 个 RVA（vaddr；本文件用「文件偏移 = vaddr - 0x4000」定位）：
//    伤害  0x0BF29150 FDamage_CalcFinalValue::CalcFinalValue
//    伤害  0x0BF30C8C FDamageComputeInfo::FillDamageComputeInfo
//    移速  0x0BC67F10 UPlayerCharMoveComp::GetMaxSpeed
//    移速  0x0F8D9224 UCharacterMovementComponent::GetMaxAcceleration
//    无敌  0x0BF37748 FDamageComputeTask::DoResult
//    无敌  0x0BF2E668 FDamage_Shield::CalcShield
//
//  ⚠️ 本机为 x86_64 雷电 + ARM 原生桥：libUE4.so 在 /proc/self/maps 里是 r--/rw-，
//     不存在 r-xp 段；因此定位函数时**不能要求可执行权限**（与 il2cpp 系不同）。
//     Dobby 仍按 ARM64 地址写入，和斌哥壳在同一环境下的工作方式一致。
//
//  防闪退设施沿用 v3.1：装钩互斥 / SIGSEGV·SIGBUS·SIGILL 保护区 + 备用栈 / 槽位熔断 /
//  幂等安装 / orig 必调 / Tick 轻量。
// ============================================================================

#include "EzlxMod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <mutex>
#include <setjmp.h>
#include <signal.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"

#define EZLX_LOG "[Ezlx]"
#define EZLX_LIB "libUE4.so"

// ============================================================================
//  ① 开关与原函数指针
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_dmgOn{false};
static std::atomic<bool> g_inv{false};
static std::atomic<int>  g_dmgMul{1};   // 1 = 关闭
static std::atomic<int>  g_spdMul{1};   // 1 = 关闭
static std::atomic<void*> g_playerActor{nullptr};

typedef void  (*Fn4_t)(void*, void*, void*, void*);
typedef void  (*Fn1_t)(void*);
typedef float (*FnF1_t)(void*);

static Fn4_t  g_origCalcFinalValue = nullptr;
static Fn4_t  g_origFillInfo       = nullptr;
static Fn1_t  g_origDoResult       = nullptr;
static Fn4_t  g_origCalcShield     = nullptr;
static FnF1_t g_origGetMaxSpeed    = nullptr;
static FnF1_t g_origGetMaxAccel    = nullptr;
static void  (*g_origPlayerTick)(void*, float) = nullptr;

// ============================================================================
//  ② 字段偏移（静态反推，见 §9.2）
// ============================================================================
enum : size_t {
    kOffDmgLo   = 0x318,   // UDamageStruct 最终伤害分量 1（int64）
    kOffDmgHi   = 0x320,   // UDamageStruct 最终伤害分量 2（int64，DoResult 消费）
    kOffTaskDmg = 0x10,    // FDamageComputeTask -> shared ptr 对象
    kOffDmgPtr  = 0x10,    // shared ptr 对象 -> UDamageStruct*
    kOffShield0 = 0x0,     // FDamageComputeResult 护盾值 1
    kOffShield1 = 0x8,     // FDamageComputeResult 护盾值 2
    kOffSourceId = 0xB8,   // UDamageStruct 攻击方 entity id
    kOffVictimId = 0xBC,   // UDamageStruct 受击方 entity id
    kOffCharEid = 0xC1C,   // ACharacterBase -> int EID（GetEid/SetEid 共用）
    kOffControllerPawn = 0x2D8,  // AController -> APawn*
};

// ============================================================================
//  ③ 并发 + 致命信号兜底 + 槽位熔断（v3.1）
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

static void TplFaultHandler(int sig, siginfo_t* si, void* /*uc*/) {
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
    if (old->sa_sigaction && old->sa_sigaction != TplFaultHandler) {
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
        LOGW(EZLX_LOG " sigaltstack failed — 兜底降级为无备用栈");
    }
}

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
    LOGI(EZLX_LOG " fault guard armed (SIGSEGV/SIGBUS/SIGILL)");
}

static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        int rc = DobbyHook(target, reinterpret_cast<dobby_dummy_func_t>(hook),
                           reinterpret_cast<dobby_dummy_func_t*>(orig));
        t_inGuard = 0;
        if (rc != 0) {
            LOGW(EZLX_LOG " %s dobby fail rc=%d", tag, rc);
            return false;
        }
        return true;
    }
    t_inGuard = 0;
    g_lastFatal = true;
    LOGW(EZLX_LOG " %s dobby SIG(%d) @%p — 槽位熔断", tag, (int)t_faultSig, (void*)t_faultAddr);
    if (orig) *orig = nullptr;
    return false;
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
    LOGW(EZLX_LOG " %s prologue read SIG(%d) @%p — 跳过", tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

static bool TryReadPtr(const void* p, void** out) {
    if (!p) return false;
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        std::memcpy(out, p, sizeof(void*));
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    return false;
}

static const int kSlotsMax = 16;
static bool g_slotDead[kSlotsMax];
static std::atomic<int> g_installedCount{0};

// ============================================================================
//  ④ 文件偏移 → 运行时地址
//     ⚠️ 不要求 x 权限：本机 ARM 原生桥下 libUE4 的代码段是 r--/rw- 分段映射。
// ============================================================================
static void* GuestOffToVa(const char* lib, uintptr_t off) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;

    char line[768];
    void* best = nullptr;
    uintptr_t bestSpan = 0;

    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, lib)) continue;
        uintptr_t start = 0, end = 0, foff = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &foff) != 4) continue;
        if (end <= start) continue;

        uintptr_t span = end - start;
        if (off >= foff && off < foff + span) {
            if (!best || span > bestSpan) {
                bestSpan = span;
                best = reinterpret_cast<void*>(start + (off - foff));
            }
        }
    }
    std::fclose(fp);
    return best;
}

static uint64_t ReadU64(const void* p, size_t off) {
    uint64_t v = 0;
    std::memcpy(&v, reinterpret_cast<const uint8_t*>(p) + off, sizeof(v));
    return v;
}

static void WriteU64(void* p, size_t off, uint64_t v) {
    std::memcpy(reinterpret_cast<uint8_t*>(p) + off, &v, sizeof(v));
}

static uint64_t MulSat(uint64_t v, int m) {
    const uint64_t kCap = 0x3FFFFFFFFFFFFFFFULL;
    if (m <= 1 || v == 0) return v;
    unsigned __int128 r = (unsigned __int128)v * (uint64_t)m;
    return r > kCap ? kCap : (uint64_t)r;
}

// ============================================================================
//  ⑤ hook 函数（符号签名见 §9.3；orig 必调）
// ============================================================================

// 记录本地玩家：APlayerController::PlayerTick 的 Pawn 字段就是当前玩家 Pawn。
static void CapturePlayerPawn(void* pawn) {
    if (!pawn) return;
    void* old = g_playerActor.exchange(pawn);
    if (old != pawn) {
        int eid = 0;
        std::memcpy(&eid, reinterpret_cast<const uint8_t*>(pawn) + kOffCharEid,
                    sizeof(eid));
        LOGI(EZLX_LOG " player pawn captured %p eid=%d", pawn, eid);
    }
}

// 仅当 UDamageStruct 的受击实体是本地玩家时返回 true。
static int ReadIntField(const void* p, size_t off) {
    int v = 0;
    if (p) std::memcpy(&v, reinterpret_cast<const uint8_t*>(p) + off, sizeof(v));
    return v;
}

static int PlayerEid() {
    return ReadIntField(g_playerActor.load(), kOffCharEid);
}

static bool IsPlayerVictim(void* dmg) {
    if (!dmg) return false;
    int playerId = PlayerEid();
    if (playerId == 0) return false;
    return ReadIntField(dmg, kOffVictimId) == playerId;
}

// 伤害：先原函数，再按倍率放大 +0x318/+0x320（无敌则清零）
static void Hooked_CalcFinalValue(void* worker, void* dmg, void* info, void* result) {
    if (g_origCalcFinalValue) g_origCalcFinalValue(worker, dmg, info, result);
    if (!dmg) return;
    if (g_inv.load() && IsPlayerVictim(dmg)) {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) {
            LOGI(EZLX_LOG " 无敌生效（仅本地玩家受击）");
        }
        WriteU64(dmg, kOffDmgLo, 0);
        WriteU64(dmg, kOffDmgHi, 0);
        return;
    }
    int m = g_dmgMul.load();
    if (m < 2) return;
    WriteU64(dmg, kOffDmgLo, MulSat(ReadU64(dmg, kOffDmgLo), m));
    WriteU64(dmg, kOffDmgHi, MulSat(ReadU64(dmg, kOffDmgHi), m));
}

// 伤害：信息填充后同样按无敌清零（覆盖跳过 CalcFinalValue 的分支）
static void Hooked_FillInfo(void* info, void* dmg, void* src, void* dst) {
    if (g_origFillInfo) g_origFillInfo(info, dmg, src, dst);
    if (g_inv.load() && IsPlayerVictim(dmg)) {
        WriteU64(dmg, kOffDmgLo, 0);
        WriteU64(dmg, kOffDmgHi, 0);
    }
}

// 无敌：结算末尾再清一次（FDamageComputeTask::DoResult 的伤害提交路径）
static void Hooked_DoResult(void* self) {
    if (g_origDoResult) g_origDoResult(self);
    if (!g_inv.load() || !self) return;
    void* holder = nullptr;
    if (!TryReadPtr(reinterpret_cast<uint8_t*>(self) + kOffTaskDmg, &holder) || !holder) return;
    void* dmg = nullptr;
    if (!TryReadPtr(reinterpret_cast<uint8_t*>(holder) + kOffDmgPtr, &dmg) || !dmg) return;
    if (!IsPlayerVictim(dmg)) return;
    WriteU64(dmg, kOffDmgLo, 0);
    WriteU64(dmg, kOffDmgHi, 0);
}

// 无敌：护盾结果清零（CalcShield 写 result+0x0/+0x8）
static void Hooked_CalcShield(void* worker, void* dmg, void* info, void* result) {
    if (g_origCalcShield) g_origCalcShield(worker, dmg, info, result);
    if (!g_inv.load() || !result || !IsPlayerVictim(dmg)) return;
    WriteU64(result, kOffShield0, 0);
    WriteU64(result, kOffShield1, 0);
}

// 移速：原返回值 × 倍率（1 = 不改）
static float Hooked_GetMaxSpeed(void* self) {
    float v = g_origGetMaxSpeed ? g_origGetMaxSpeed(self) : 0.0f;
    int m = g_spdMul.load();
    return (m >= 2) ? v * (float)m : v;
}

static float Hooked_GetMaxAccel(void* self) {
    float v = g_origGetMaxAccel ? g_origGetMaxAccel(self) : 0.0f;
    int m = g_spdMul.load();
    return (m >= 2) ? v * (float)m : v;
}

// 本地 PlayerController 每帧 tick：从 AController+0x2D8 取当前玩家 Pawn。
static void Hooked_PlayerTick(void* self, float delta) {
    if (g_origPlayerTick) g_origPlayerTick(self, delta);
    void* pawn = nullptr;
    if (TryReadPtr(reinterpret_cast<uint8_t*>(self) + kOffControllerPawn, &pawn)) {
        CapturePlayerPawn(pawn);
    }
}

// ============================================================================
//  ⑥ 挂点表（文件偏移 = vaddr - 0x4000；expectInsn 为 12B 序言首 4 字节）
// ============================================================================
struct HookSlot {
    const char* tag;
    uintptr_t   fileOff;
    uint32_t    expectInsn;
    void*       hookFn;
    void**      origPtr;
};

static const HookSlot kSlots[] = {
    {"CalcFinalValue", 0x0BF25150, 0xD10283FFu, (void*)Hooked_CalcFinalValue, (void**)&g_origCalcFinalValue},
    {"FillInfo",       0x0BF2CC8C, 0xD101C3FFu, (void*)Hooked_FillInfo,       (void**)&g_origFillInfo},
    {"GetMaxSpeed",    0x0BC63F10, 0xFC1D0FE8u, (void*)Hooked_GetMaxSpeed,    (void**)&g_origGetMaxSpeed},
    {"GetMaxAccel",    0x0F8D5224, 0xD10043FFu, (void*)Hooked_GetMaxAccel,    (void**)&g_origGetMaxAccel},
    {"DoResult",       0x0BF33748, 0xD10583FFu, (void*)Hooked_DoResult,       (void**)&g_origDoResult},
    {"CalcShield",     0x0BF2A668, 0xD103C3FFu, (void*)Hooked_CalcShield,     (void**)&g_origCalcShield},
    {"PlayerTick",     0x0FEC024C, 0x6DBC2BEbu, (void*)Hooked_PlayerTick,     (void**)&g_origPlayerTick},
};
static const int kSlotsCount = (int)(sizeof(kSlots) / sizeof(kSlots[0]));

static bool HookOne(const HookSlot& s) {
    if (s.origPtr && *s.origPtr) return true;   // 幂等
    void* va = GuestOffToVa(EZLX_LIB, s.fileOff);
    if (!va) {
        LOGW(EZLX_LOG " %s off=0x%lX not found in maps", s.tag, (unsigned long)s.fileOff);
        return false;
    }
    uint32_t got = 0;
    if (!ReadU32Guarded(s.tag, va, &got)) return false;
    if (got != s.expectInsn) {
        LOGW(EZLX_LOG " %s prologue drift got=0x%08X want=0x%08X — 拒绝安装",
             s.tag, got, s.expectInsn);
        return false;
    }
    if (!DobbyHookGuarded(s.tag, va, s.hookFn, s.origPtr)) return false;
    LOGI(EZLX_LOG " %s hooked off=0x%lX va=%p", s.tag, (unsigned long)s.fileOff, va);
    return true;
}

static int InstallAllHooks() {
    int ok = 0, dead = 0;
    for (int i = 0; i < kSlotsCount && i < kSlotsMax; ++i) {
        if (g_slotDead[i]) { ++dead; continue; }
        g_lastFatal = false;
        if (HookOne(kSlots[i])) {
            ++ok;
        } else if (g_lastFatal) {
            g_slotDead[i] = true;
            LOGW(EZLX_LOG " slot[%d] %s 熔断", i, kSlots[i].tag);
        }
    }
    LOGI(EZLX_LOG " install pass: ok=%d dead=%d/%d", ok, dead, kSlotsCount);
    if (ok > 0) g_anyHooked.store(true);
    g_installedCount.store(ok);
    return ok;
}

// ============================================================================
//  ⑦ 懒装：全关 = 0 hook；首次开启一次性安装（之后由开关门控内部逻辑）
// ============================================================================
static bool AnyFeatureOn() {
    return g_dmgOn.load() || g_inv.load() || g_dmgMul.load() >= 2 || g_spdMul.load() >= 2;
}

static void SyncHooks() {
    if (!g_libReady.load() || !AnyFeatureOn()) return;
    if (g_anyHooked.load()) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_anyHooked.load()) return;
    InstallAllHooks();
}

// ============================================================================
//  ⑧ 生命周期回调
// ============================================================================
bool Ezlx_TryInit(JavaVM* /*vm*/) {
    if (!isLibraryLoaded(EZLX_LIB)) return false;
    // 本机为 houdini(ARM 原生桥) 环境：进程级 SIGSEGV/SIGILL 处理器会干扰翻译层，
    // 启动期一律不装（实测装了就 4s 内 SIGSEGV）。仅在真正装钩前按需启用。
    g_libReady.store(true);
    LOGI(EZLX_LOG " libUE4 ready (feature hooks 懒装)");
    return true;
}

bool Ezlx_IsReady() {
    return g_libReady.load();
}

void Ezlx_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case EZLX_FEAT_DMG:
            g_dmgOn.store(enabled);
            if (!enabled) g_dmgMul.store(1);
            LOGI(EZLX_LOG " 伤害倍率 开关 %s", enabled ? "ON" : "OFF");
            break;
        case EZLX_FEAT_SPD:
            if (!enabled) g_spdMul.store(1);
            LOGI(EZLX_LOG " 移速倍率 开关 %s", enabled ? "ON" : "OFF");
            break;
        case EZLX_FEAT_INV:
            g_inv.store(enabled);
            LOGI(EZLX_LOG " 无敌 %s", enabled ? "ON" : "OFF");
            break;
        default: break;
    }
    SyncHooks();
}

void Ezlx_OnValueChanged(int featNum, int value) {
    if (value < 1) value = 1;
    switch (featNum) {
        case EZLX_FEAT_DMG:
            if (value > 100) value = 100;
            g_dmgMul.store(value);
            g_dmgOn.store(value >= 2);
            LOGI(EZLX_LOG " 伤害倍率 值=%d", value);
            break;
        case EZLX_FEAT_SPD:
            if (value > 5) value = 5;
            g_spdMul.store(value);
            LOGI(EZLX_LOG " 移速倍率 值=%d", value);
            break;
        default: break;
    }
    SyncHooks();
}

void Ezlx_Tick(const bool* features, const int* values) {
    if (!features) return;
    g_inv.store(features[EZLX_FEAT_INV]);
    g_dmgOn.store(features[EZLX_FEAT_DMG]);
    if (values) {
        int d = values[EZLX_FEAT_DMG];
        int s = values[EZLX_FEAT_SPD];
        g_dmgMul.store(d < 1 ? 1 : (d > 100 ? 100 : d));
        g_spdMul.store(s < 1 ? 1 : (s > 5 ? 5 : s));
    } else {
        if (!features[EZLX_FEAT_DMG]) g_dmgMul.store(1);
        if (!features[EZLX_FEAT_SPD]) g_spdMul.store(1);
    }

    if (!g_libReady.load() && isLibraryLoaded(EZLX_LIB)) {
        g_libReady.store(true);
        LOGI(EZLX_LOG " libUE4 ready (via Tick)");
    }
    SyncHooks();
}

void Ezlx_ForceClear() {
    g_dmgOn.store(false);
    g_inv.store(false);
    g_dmgMul.store(1);
    g_spdMul.store(1);
}
