// ============================================================================
//  跑跑卡丁车 1.48.2 · 定制版（ppkdc1）— 游戏模块
//
//  独立于原版 PpkdcMod：
//    · 菜单去掉「提前跑」，换成「无限防御」（PPKDC1_FEAT_DEFENSE）
//    · 保留「速度倍率 / 集气速度 / 加速」（仍共用 Time.get_deltaTime → timeScale）
//    · game_id = ppkdc1（Ppkdc1Entry.cpp）
//
//  防闪退设施沿用标准骨架 v3.1：懒装 / 双路径挂点 / RVA 序言校验 /
//  orig 必调 / reenter 防递归 / SafeWrite / 并发装钩互斥 / 信号保护区 / 槽位熔断。
//
//  无限防御（静态证据见 10_docs/跑跑卡丁车/跑跑卡丁车_1.48.2_ppkdc1_定制无限防御.md）：
//    ItemSyncLocalServer.UseItemProcedure.CommonEffected 在应用道具效果前调用
//      int TryReplaceEffect(KartBase roomMember, KartBase ownerMember, int itemType)
//    返回非 0 = 防御成功（返回值为防御用的 buffID），随后 CommonEffected 触发
//    OnItemDefenced 并直接返回，不落地该道具效果。
//    本定制挂钩 TryReplaceEffect：当「无限防御」开启、目标是本地玩家
//    （KartBase.data @0x238 → KartData.carType @0x14 == EKartType.MyKart == 0）
//    且道具来自别的玩家（owner 非本地）时，直接返回 BUFF_SHIELD(6005)，
//    跳过原函数（不消耗任何 buff）→ 等效永久护盾 / 无视其他玩家道具。
// ============================================================================

#include "Ppkdc1Mod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>

#include <mutex>
#include <setjmp.h>
#include <signal.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;

#define TPL_LOG "[Ppkdc1]"
#define TPL_TARGET_LIB sec_lib_il2cpp()

// ============================================================================
//  ① 开关与 orig 指针
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<int>  g_spd{1};            // 速度档位 1–5
static std::atomic<bool> g_charge{false};     // 集气速度
static std::atomic<bool> g_defense{false};    // 无限防御
static std::atomic<bool> g_accel{false};      // 加速
static std::atomic<bool> g_reenter{false};

// UnityEngine.Time.get_deltaTime() —— 静态方法，末参 MethodInfo*
typedef float (*GetDeltaTime_t)(void* method);
static GetDeltaTime_t g_origGetDeltaTime = nullptr;

// UnityEngine.Time.set_timeScale(float) —— 静态方法；只解析不挂钩
typedef void (*SetTimeScale_t)(float value, void* method);
static SetTimeScale_t g_setTimeScale = nullptr;

// ItemSyncLocalServer.UseItemProcedure.TryReplaceEffect(KartBase, KartBase, EFFECT_ITEM_TYPE) → int
typedef int (*TryReplaceEffect_t)(void* self, void* roomMember, void* ownerMember, int itemType);
static TryReplaceEffect_t g_origTryReplaceEffect = nullptr;

// 已写入/待恢复的时间缩放（0 = 从未写过）
static std::atomic<int> g_appliedTsX10{0};
static std::atomic<uint32_t> g_tsForced{0};
static std::atomic<uint32_t> g_tsCalls{0};
static std::atomic<uint64_t> g_lastResolveMs{0};

// 无限防御观测计数（L2/L3 logcat 证据：calls 证明挂点被调用，blocked 证明生效）
static std::atomic<uint32_t> g_defCalls{0};
static std::atomic<uint32_t> g_defBlocked{0};

static uint64_t Ppkdc1NowMs() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec / 1000000L);
}

// ============================================================================
//  ② 字段偏移与 RVA（仅 1.48.2 vc1608 / libil2cpp.so sha256 f58deb29…6bf9）
// ============================================================================
enum : size_t {
    // KartBase.data @0x238 : KartData；KartData.carType @0x14 : EKartType
    // EKartType（1.48.2 metadata 枚举默认值）: NONE=-1, MyKart=0, NetKart=1,
    // NetInvisibleKart=2, AIKart=3, AIInvisibleKart=4, GhostKart=5, ...
    kOffKartData = 0x238,
    kOffKartDataCarType = 0x14,
};
enum : int {
    kEKartTypeMyKart = 0,
    kShieldBuffId = 6005,      // 0x1775 = ResTable.BUFF.BUFF_SHIELD / EFFECT_ITEM_TYPE.SHIELD
};
enum : uintptr_t {
    // UnityEngine.Time.get_deltaTime（原版同锚点，1.48.2）
    kRvaGetDeltaTime = 0x54484D0u,
    // ItemSyncLocalServer.UseItemProcedure.TryReplaceEffect
    // CommonEffected(0x4A14AD8) 唯一调用者；入口 16 B 窗口内无其他方法入口
    kRvaTryReplaceEffect = 0x4A15890u,
};
enum : uint32_t {
    // 磁盘原序言：f3 0f 1e f8 fd 7b 01 a9 fd 43 00 91
    kInsnGetDeltaTime = 0xF81E0FF3u,       // str x19, [sp, #-0x20]!
    // 磁盘原序言：ff 43 02 d1 fc 6f 03 a9 …（sub sp, sp, #0x90）
    kInsnTryReplaceEffect = 0xD10243FFu,
};
enum : int {
    kSpdMin = 1,
    kSpdMax = 5,
};

// ============================================================================
//  ③ 安全助手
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
//  ④ 并发 + 致命信号兜底 + 槽位熔断（标准骨架 v3.1）
// ============================================================================
static std::mutex g_installMutex;
static std::mutex g_guardMutex;

static thread_local sigjmp_buf              t_faultJmp;
static thread_local volatile sig_atomic_t   t_inGuard    = 0;
static thread_local volatile sig_atomic_t   t_faultDepth = 0;
static thread_local volatile int            t_faultSig   = 0;
static thread_local volatile void*          t_faultAddr  = nullptr;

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
        LOGW(TPL_LOG " sigaltstack failed — 兜底降级为无备用栈");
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
    LOGI(TPL_LOG " fault guard armed (SIGSEGV/SIGBUS/SIGILL, altstack=%zu)",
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
            LOGW(TPL_LOG " %s dobby fail rc=%d", tag, rc);
            return false;
        }
        return true;
    }
    t_inGuard = 0;
    g_lastFatal = true;
    LOGW(TPL_LOG " %s dobby SIG(%d) @%p — 槽位熔断，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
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
    LOGW(TPL_LOG " %s prologue read SIG(%d) @%p — 跳过该槽位",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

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

static const int kSlotsMax = 64;
static bool g_slotDead[kSlotsMax];
static std::atomic<int> g_installedCount{0};

// ============================================================================
//  ⑤ 双路径挂点机器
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
        if (!std::strchr(perm, 'x')) continue;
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
    uintptr_t   rva;
    uint32_t    expectInsn;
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
//  ⑥ hook 函数与挂点表
// ============================================================================
static bool AnySpeedFeatureOn() {
    return g_charge.load() || g_accel.load();
}

static bool AnyFeatureOn() {
    return AnySpeedFeatureOn() || g_defense.load();
}

static void ResolveSetTimeScale() {
    if (g_setTimeScale || !EnsureApi()) return;
    const uint64_t now = Ppkdc1NowMs();
    const uint64_t last = g_lastResolveMs.load();
    if (last != 0 && now - last < 2000) return;
    g_lastResolveMs.store(now);
    void* k = FindClassNs("UnityEngine", "Time");
    if (!k) k = GetApi().FindClassByShortName("Time");
    if (!k) return;
    void* mi = GetApi().GetMethod(k, "set_timeScale", 1);
    if (!mi) return;
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) return;
    g_setTimeScale = reinterpret_cast<SetTimeScale_t>(fn);
    LOGI(TPL_LOG " resolved Time.set_timeScale @%p", fn);
}

static float FastTimeScaleForLevel(int v) {
    float ts = 1.0f + static_cast<float>(v) * 0.1f;
    if (ts > 7.0f) ts = 7.0f;
    return ts;
}

static float Hooked_GetDeltaTime(void* method) {
    if (!g_origGetDeltaTime) return 0.0166667f;

    if (AnySpeedFeatureOn() && !g_reenter.exchange(true)) {
        if (g_setTimeScale) {
            const int v = g_spd.load();
            const float ts = FastTimeScaleForLevel(v);
            g_setTimeScale(ts, nullptr);
            g_appliedTsX10.store(static_cast<int>(ts * 10.0f + 0.5f));
            g_tsForced.fetch_add(1);
        }
        g_reenter.store(false);
    }
    g_tsCalls.fetch_add(1);
    return g_origGetDeltaTime(method);
}

static void RestoreTimeScaleOnce() {
    if (g_appliedTsX10.load() == 10) return;
    ResolveSetTimeScale();
    if (!g_setTimeScale) return;
    if (g_reenter.exchange(true)) return;
    g_setTimeScale(1.0f, nullptr);
    g_reenter.store(false);
    g_appliedTsX10.store(10);
    LOGI(TPL_LOG " timeScale restored to 1.0");
}

// 本地玩家判定：KartBase.data (+0x238) → KartData.carType (+0x14) == EKartType.MyKart
static bool IsLocalPlayerKart(void* kart) {
    if (!OkPtr(kart)) return false;
    void* data = Il2Cpp::ReadPtr(kart, kOffKartData);
    if (!OkPtr(data)) return false;
    const int32_t carType = Il2Cpp::ReadI32(data, kOffKartDataCarType);
    return carType == kEKartTypeMyKart;
}

// ItemSyncLocalServer.UseItemProcedure.TryReplaceEffect(self, roomMember, ownerMember, itemType)
static int Hooked_TryReplaceEffect(void* self, void* roomMember, void* ownerMember, int itemType) {
    g_defCalls.fetch_add(1);
    if (g_defense.load()) {
        if (IsLocalPlayerKart(roomMember)) {
            // owner 为空 = 场景/无主道具；owner 非本地 = 其他玩家的道具。
            // 本地玩家自己使用的道具（ownerMember 同为本地）继续走原逻辑。
            const bool ownerIsLocal = IsLocalPlayerKart(ownerMember);
            if (!ownerIsLocal) {
                const uint32_t n = g_defBlocked.fetch_add(1) + 1;
                if (n == 1 || n == 2 || n == 5 || n == 10 || (n % 50) == 0) {
                    LOGI(TPL_LOG " defense blocked #%u item=%d target=%p owner=%p",
                         n, itemType, roomMember, ownerMember);
                }
                return kShieldBuffId;  // 6005 → CommonEffected 走 OnItemDefenced 并返回，效果不落地
            }
        }
    }
    if (!g_origTryReplaceEffect) return 0;
    return g_origTryReplaceEffect(self, roomMember, ownerMember, itemType);
}

static const HookSlot kSlots[] = {
    {"get_deltaTime", kRvaGetDeltaTime, kInsnGetDeltaTime,
     "UnityEngine", "Time", "get_deltaTime", 0,
     (void*)Hooked_GetDeltaTime, (void**)&g_origGetDeltaTime},
    {"TryReplaceEffect", kRvaTryReplaceEffect, kInsnTryReplaceEffect,
     "ItemSyncLocalServer", "UseItemProcedure", "TryReplaceEffect", 3,
     (void*)Hooked_TryReplaceEffect, (void**)&g_origTryReplaceEffect},
};

// ============================================================================
//  ⑦ 分组安装 + 懒装（全开关关 = 0 hook）
// ============================================================================
static const int kSlotsCount = (int)(sizeof(kSlots) / sizeof(kSlots[0]));

static int InstallBattleHooks() {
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
    if (ok > 0) g_anyHooked.store(true);
    return ok;
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!AnyFeatureOn()) return;
    if (g_installedCount.load() >= kSlotsCount) return;

    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_installedCount.load() >= kSlotsCount) return;
    g_installedCount.store(InstallBattleHooks());
}

// ============================================================================
//  ⑧ 对外接口（ModEntry.h 注册表契约）
// ============================================================================
bool Ppkdc1_TryInit(JavaVM* /*vm*/) {
    if (g_libReady.load()) return true;
    if (!isLibraryLoaded(TPL_TARGET_LIB)) return false;

    InstallFaultGuard();
    g_libReady.store(true);
    SyncHooks();
    LOGI(TPL_LOG " lib ready (dual-path, lazy hooks)");
    return true;
}

bool Ppkdc1_IsReady() {
    return g_libReady.load();
}

void Ppkdc1_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case PPKDC1_FEAT_CHARGE:  g_charge.store(enabled); break;
        case PPKDC1_FEAT_DEFENSE: g_defense.store(enabled); break;
        case PPKDC1_FEAT_ACCEL:   g_accel.store(enabled); break;
        default: break;
    }
    if (featNum == PPKDC1_FEAT_DEFENSE) {
        LOGI(TPL_LOG " 无限防御 %s", enabled ? "ON" : "OFF");
    }
    SyncHooks();
}

void Ppkdc1_OnValueChanged(int featNum, int value) {
    if (featNum == PPKDC1_FEAT_SPD) {
        int v = value;
        if (v < kSpdMin) v = kSpdMin;
        if (v > kSpdMax) v = kSpdMax;
        g_spd.store(v);
        LOGI(TPL_LOG " speed level=%d (ts=%.1fx)", v, (double)FastTimeScaleForLevel(v));
    }
}

void Ppkdc1_Tick(const bool* features, const int* values) {
    if (!features || !values) return;

    g_charge.store(features[PPKDC1_FEAT_CHARGE]);
    g_defense.store(features[PPKDC1_FEAT_DEFENSE]);
    g_accel.store(features[PPKDC1_FEAT_ACCEL]);
    {
        int v = values[PPKDC1_FEAT_SPD];
        if (v < kSpdMin) v = kSpdMin;
        if (v > kSpdMax) v = kSpdMax;
        g_spd.store(v);
    }

    if (!g_libReady.load() && isLibraryLoaded(TPL_TARGET_LIB)) {
        InstallFaultGuard();
        g_libReady.store(true);
        LOGI(TPL_LOG " lib ready (via Tick fallback)");
    }
    SyncHooks();
    if (AnySpeedFeatureOn()) {
        ResolveSetTimeScale();
    } else {
        RestoreTimeScaleOnce();
    }
}

void Ppkdc1_ForceClear() {
    g_charge.store(false);
    g_defense.store(false);
    g_accel.store(false);
    g_spd.store(kSpdMin);
    g_reenter.store(false);
    RestoreTimeScaleOnce();
    LOGI(TPL_LOG " ForceClear (defense off, calls=%u blocked=%u)",
         g_defCalls.load(), g_defBlocked.load());
}
