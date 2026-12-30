// ============================================================================
//  植物大战僵尸2 4.3.42 TapTap（定制）— 星光版私有 native hook（libzwdzjs2dz_hook.so）
//  4.3.42 单版本 libSrc.so（SHA-256 35d5d71f...），无热更库；挂点序言逐一校验，fail closed。
//  6 项功能：无限阳光 / 放置无CD / 自动拾取阳光金币 / 植物无敌 / 重叠种植 / 战斗加速
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <setjmp.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include "dobby.h"

#define TPL_LOG "[Zwdzjs2Dz]"
#define TPL_TARGET_LIB "libSrc.so"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Zwdzjs2Dz", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Zwdzjs2Dz", __VA_ARGS__)

static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_sun{false};
static std::atomic<bool> g_noCd{false};
static std::atomic<bool> g_autoCollect{false};
static std::atomic<bool> g_invincible{false};
static std::atomic<bool> g_overlap{false};
static std::atomic<int> g_speed{0};
static std::atomic<uintptr_t> g_boardAddr{0};
static std::atomic<bool> g_antiHackHooked{false};
static std::atomic<bool> g_reenter{false};
static std::atomic<bool> g_inSunUpdate{false};

typedef int (*LuaCFunction_t)(void* luaState);
typedef void (*ObjectCall_t)(void* self);
typedef void (*BoardDraw_t)(void* self, void* arg);
typedef void* (*ToluaToUserType_t)(void* luaState, int index, const char* type);

static LuaCFunction_t g_origSetCooldown = nullptr;
static LuaCFunction_t g_origGetPacketCd = nullptr;
static LuaCFunction_t g_origGetStartCd = nullptr;
static LuaCFunction_t g_origSetStartCd = nullptr;
static ObjectCall_t g_origCdStartReal = nullptr;
static ObjectCall_t g_origCdReady = nullptr;
static BoardDraw_t g_origBoardDraw = nullptr;
static int (*g_origAntiHack)() = nullptr;
static ToluaToUserType_t g_toluaToUserType = nullptr;

static BoardDraw_t g_origSunSet = nullptr;
static ObjectCall_t g_origCollectableUpdate = nullptr;
static ObjectCall_t g_origBaseCollect = nullptr;
typedef void (*PlantDamageFn)(void*, void*);
static PlantDamageFn g_origPlantDamageA = nullptr;
static PlantDamageFn g_origPlantDamageB = nullptr;
typedef int (*PlantCheckFn)(void*, void*, void*, void*, int, int);
static PlantCheckFn g_origPlantCheck = nullptr;
static LuaCFunction_t g_origSetTimeScale = nullptr;
static ObjectCall_t g_origTimeUpdate = nullptr;

enum : size_t {
    kOffSunEncoded = 0x32c,   // 4.3.42: Board 阳光编码字段
    kOffSunSeed = 0x330,      // 4.3.42: 编码种子
    kOffLuaCdA = 0x38,        // PlantPropertySheet PacketCooldown (float)
    kOffLuaCdB = 0x3c,        // PlantPropertySheet StartingCooldown (float)
    kOffCdEnd = 0x1b4,        // SeedPacket 冷却结束时间 (float)
    kOffCdAux = 0x1b8,
    kOffCdFlag = 0x260,       // SeedPacket 就绪标记 (u8)
};

// ---- 内存可读/可写区间缓存（/proc/self/maps）----
struct Range { uintptr_t start; uintptr_t end; };
static std::mutex g_mapMutex;
static std::vector<Range> g_readRanges;
static std::vector<Range> g_writeRanges;

static void ReloadMapsLocked() {
    g_readRanges.clear();
    g_writeRanges.clear();
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return;
    char line[768];
    while (std::fgets(line, sizeof(line), fp)) {
        unsigned long s = 0, e = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s", &s, &e, perm) != 3 || e <= s) continue;
        if (perm[0] == 'r') g_readRanges.push_back({(uintptr_t)s, (uintptr_t)e});
        if (perm[0] == 'r' && perm[1] == 'w') g_writeRanges.push_back({(uintptr_t)s, (uintptr_t)e});
    }
    std::fclose(fp);
}

static bool InRanges(const std::vector<Range>& rs, uintptr_t a, size_t len) {
    if (len == 0) return true;
    if (a + len < a) return false;
    for (const Range& r : rs) if (a >= r.start && a + len <= r.end) return true;
    return false;
}

// Android 14 arm64（Scudo TBI）：堆指针高 8 位带 tag（如 0xb400007d...），/proc/self/maps 列的是未打 tag 的地址。
// 范围比较前必须去掉高 8 位，否则 OkRange 恒 false，所有 SafeRead/SafeWrite 静默失效。
static inline uintptr_t UntagPtr(uintptr_t p) { return p & 0x00FFFFFFFFFFFFFFULL; }

static bool OkRange(void* obj, size_t off, size_t len, bool write) {
    if (!obj) return false;
    uintptr_t base = UntagPtr(reinterpret_cast<uintptr_t>(obj));
    uintptr_t addr = base + off;
    if (addr < base) return false;
    std::lock_guard<std::mutex> lk(g_mapMutex);
    if (g_readRanges.empty()) ReloadMapsLocked();
    const std::vector<Range>& rs = write ? g_writeRanges : g_readRanges;
    if (InRanges(rs, addr, len)) return true;
    ReloadMapsLocked();
    return InRanges(rs, addr, len);
}

static int32_t SafeReadI32(void* obj, size_t off, int32_t defv) {
    if (!OkRange(obj, off, 4, false)) return defv;
    return *reinterpret_cast<volatile int32_t*>(UntagPtr(reinterpret_cast<uintptr_t>(obj)) + off);
}

static void SafeWriteI32(void* obj, size_t off, int32_t v) {
    if (!OkRange(obj, off, 4, true)) return;
    *reinterpret_cast<volatile int32_t*>(UntagPtr(reinterpret_cast<uintptr_t>(obj)) + off) = v;
}

static void SafeWriteU8(void* obj, size_t off, uint8_t v) {
    if (!OkRange(obj, off, 1, true)) return;
    *reinterpret_cast<volatile uint8_t*>(UntagPtr(reinterpret_cast<uintptr_t>(obj)) + off) = v;
}

static float SafeReadF32(void* obj, size_t off, float defv) {
    if (!OkRange(obj, off, 4, false)) return defv;
    return *reinterpret_cast<volatile float*>(UntagPtr(reinterpret_cast<uintptr_t>(obj)) + off);
}

static void SafeWriteF32(void* obj, size_t off, float v) {
    if (!OkRange(obj, off, 4, true)) return;
    *reinterpret_cast<volatile float*>(UntagPtr(reinterpret_cast<uintptr_t>(obj)) + off) = v;
}

// ---- 致命信号兜底（Dobby 装钩/读序言保护区）----
static std::mutex g_installMutex;
static thread_local sigjmp_buf t_faultJmp;
static thread_local volatile sig_atomic_t t_inGuard = 0;
static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;
static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::atomic<bool> g_guardArmed{false};
static std::mutex g_guardMutex;
static bool g_lastFatal = false;

static void FaultHandler(int sig, siginfo_t* si, void*) {
    if (t_inGuard) {
        t_inGuard = 0;
        siglongjmp(t_faultJmp, 1);
    }
    const struct sigaction* old = (sig == SIGSEGV) ? &g_oldSegv : (sig == SIGBUS) ? &g_oldBus : &g_oldIll;
    if (old->sa_sigaction && old->sa_sigaction != FaultHandler) {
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
    ss.ss_sp = t_altStack;
    ss.ss_size = sizeof(t_altStack);
    if (sigaltstack(&ss, nullptr) != 0) LOGW(TPL_LOG " sigaltstack failed");
}

static void InstallFaultGuard() {
    if (g_guardArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_guardMutex);
    if (g_guardArmed.load()) return;
    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = FaultHandler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &g_oldSegv);
    sigaction(SIGBUS, &sa, &g_oldBus);
    sigaction(SIGILL, &sa, &g_oldIll);
    g_guardArmed.store(true);
    LOGI(TPL_LOG " fault guard armed");
}

static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    ArmFaultGuardForThread();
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
    LOGW(TPL_LOG " %s dobby fatal signal, slot skipped", tag);
    if (orig) *orig = nullptr;
    return false;
}

static bool ReadU32Guarded(const char* tag, const void* p, uint32_t* out) {
    ArmFaultGuardForThread();
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        *out = *reinterpret_cast<const volatile uint32_t*>(p);
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    LOGW(TPL_LOG " %s prologue read fault, skip", tag);
    return false;
}

// ---- /proc/self/maps 定位 libSrc.so 文件偏移 -> 运行时 VA ----
static bool IsLibMapLine(const char* line, const char* lib) {
    return std::strstr(line, lib) != nullptr && std::strstr(line, ".so") != nullptr;
}

static bool isLibraryLoaded(const char* lib) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[768];
    bool found = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (IsLibMapLine(line, lib)) { found = true; break; }
    }
    std::fclose(fp);
    return found;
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
        if (fileOff >= off && fileOff < off + span && span > bestSpan) {
            bestSpan = span;
            best = reinterpret_cast<void*>(start + (fileOff - off));
        }
    }
    std::fclose(fp);
    return best;
}

static bool HookAtRva(const char* tag, uintptr_t rva, uint32_t expectInsn, void* hook, void** orig) {
    void* va = FileOffToVa(TPL_TARGET_LIB, rva);
    if (!va) {
        LOGW(TPL_LOG " %s rva 0x%lx not in RX — fail closed", tag, (unsigned long)rva);
        return false;
    }
    if (expectInsn) {
        uint32_t got = 0;
        if (!ReadU32Guarded(tag, va, &got)) return false;
        if (got != expectInsn) {
            LOGW(TPL_LOG " %s rva drift got=0x%08X want=0x%08X — fail closed", tag, got, expectInsn);
            return false;
        }
    }
    if (!DobbyHookGuarded(tag, va, hook, orig)) {
        LOGW(TPL_LOG " %s dobby fail @rva 0x%lx", tag, (unsigned long)rva);
        return false;
    }
    LOGI(TPL_LOG " %s hooked @rva 0x%lx", tag, (unsigned long)rva);
    return true;
}

// ---- 4.3.42 阳光编码：enc(v,seed) = ror32(v ^ seed, (-seed) & 31) ----
static uint32_t Ror32(uint32_t v, uint32_t n) {
    n &= 31u;
    if (n == 0) return v;
    return (v >> n) | (v << (32u - n));
}

// 4.3.42 真实阳光字段是 Board +0x33c（密钥在 +0x340）：decode = ror32(v,key&31) ^ key。
// +0x32c/+0x334 是另一对编码副本，实测不是显示阳光，不再改写。
static void ForceSun9000(void* board) {
    if (!board) return;
    int32_t key = SafeReadI32(board, 0x340, 0);
    uint32_t enc = Ror32(static_cast<uint32_t>(9000) ^ static_cast<uint32_t>(key),
                         static_cast<uint32_t>(-key) & 31u);
    SafeWriteI32(board, 0x33c, static_cast<int32_t>(enc));
}

// 4.3.42 阳光写入函数 0x24af720(x0=Board, w1=newValue) 只维护 +0x32c/+0x334 副本；
// 在这里捕获 Board 指针，供 WatchThread 每 100ms 把真实阳光 +0x33c 压回 9000。
static void Hooked_SunSet(void* board, void* arg) {
    if (board) g_boardAddr.store(reinterpret_cast<uintptr_t>(board));
    if (g_origSunSet) g_origSunSet(board, arg);
    if (g_sun.load() && board) ForceSun9000(board);
}

// ---- 冷却：PlantPropertySheet PacketCooldown/StartingCooldown 是 float（+0x38/+0x3c）----
static void ClearLuaCooldown(void* luaState) {
    if (!g_noCd.load() || !luaState || !g_toluaToUserType) return;
    void* self = g_toluaToUserType(luaState, 1, nullptr);
    if (!self) return;
    SafeWriteF32(self, kOffLuaCdA, 0.0f);
    SafeWriteF32(self, kOffLuaCdB, 0.0f);
}

static int Hooked_SetCooldown(void* luaState) {
    int rc = g_origSetCooldown ? g_origSetCooldown(luaState) : 0;
    ClearLuaCooldown(luaState);
    return rc;
}

static int Hooked_GetPacketCd(void* luaState) {
    int rc = g_origGetPacketCd ? g_origGetPacketCd(luaState) : 0;
    ClearLuaCooldown(luaState);
    return rc;
}

static int Hooked_GetStartCd(void* luaState) {
    int rc = g_origGetStartCd ? g_origGetStartCd(luaState) : 0;
    ClearLuaCooldown(luaState);
    return rc;
}

static int Hooked_SetStartCd(void* luaState) {
    int rc = g_origSetStartCd ? g_origSetStartCd(luaState) : 0;
    ClearLuaCooldown(luaState);
    return rc;
}

// SeedPacket 冷却：写 +0x1b4（float）与 +0x260（u8）。
static void Hooked_CdStartReal(void* self) {
    if (g_origCdStartReal) g_origCdStartReal(self);
    if (!g_noCd.load() || !self) return;
    SafeWriteF32(self, kOffCdEnd, 0.0f);
    SafeWriteU8(self, kOffCdAux, 0);
}

static void Hooked_CdReady(void* self) {
    if (g_noCd.load() && self && !g_reenter.load()) {
        g_reenter.store(true);
        SafeWriteF32(self, kOffCdEnd, 0.0f);
        SafeWriteU8(self, kOffCdFlag, 0);
        g_reenter.store(false);
    }
    if (g_origCdReady) g_origCdReady(self);
    if (g_noCd.load() && self && !g_reenter.load()) {
        g_reenter.store(true);
        SafeWriteF32(self, kOffCdEnd, 0.0f);
        SafeWriteU8(self, kOffCdFlag, 0);
        g_reenter.store(false);
    }
}

// ---- 自动拾取：Collectable 更新函数 0x35fdd34 ----
// 读 +0x2b8（自动收取标记）与 +0x2a0（超时阈值），我们强制打开自动收取标记。
static void Hooked_CollectableUpdate(void* self) {
    if (g_autoCollect.load() && self && !g_reenter.load()) {
        g_reenter.store(true);
        SafeWriteU8(self, 0x2b8, 1);
        SafeWriteF32(self, 0x2a0, 0.0f);
        g_reenter.store(false);
    }
    g_inSunUpdate.store(true);
    if (g_origCollectableUpdate) g_origCollectableUpdate(self);
    g_inSunUpdate.store(false);
    if (g_autoCollect.load() && self && !g_reenter.load()) {
        g_reenter.store(true);
        SafeWriteU8(self, 0x2b8, 1);
        g_reenter.store(false);
    }
}

// ---- 自动拾取（通用）：Collectable 基类 Update 0x35eed6c（金币/能量豆等所有收集物都会调它）----
// 0x35ef488 是玩家点中收集物时的事件派发（监听器完成奖励结算），阳光自动收取也走它。
static void (*g_collectDispatch)(void*) = nullptr;
static void Hooked_BaseCollectableUpdate(void* self) {
    if (g_origBaseCollect) g_origBaseCollect(self);
    if (!g_autoCollect.load() || !self || g_inSunUpdate.load() || g_reenter.load()) return;
    g_reenter.store(true);
    if (!g_collectDispatch) g_collectDispatch = reinterpret_cast<void(*)(void*)>(FileOffToVa(TPL_TARGET_LIB, 0x35ef488));
    if (g_collectDispatch) g_collectDispatch(self);
    g_reenter.store(false);
}

// ---- 植物无敌：Plant 两个扣血入口（基类 vtable 槽位 35/36：0x3a5271c / 0x3a53c3c）----
// 签名 void (Plant* this, DamageEvent* ev)；真实 HP 在 Plant+0x188（上限 +0x18c，+0x180 为同步值）。
// 伤害量在 ev+0x08（float）；原函数在伤害 < 0.001 时直接返回。一锤炸死走 ev+0x10 标志位触发的
// 独立秒杀路径（0x3a53518），在伤害量判断之前执行，因此只把伤害量清零不会拦住秒杀。
static void PlantDamageWithInvincible(void* plant, void* ev, PlantDamageFn orig) {
    if (!orig) return;
    if (g_invincible.load() && plant && ev && OkRange(ev, 0x8, 4, true)) {
        float dmg = SafeReadF32(ev, 0x8, 0.0f);
        if (dmg > 0.0f) {
            SafeWriteF32(ev, 0x8, 0.0f);
            orig(plant, ev);
            SafeWriteF32(ev, 0x8, dmg);
            return;
        }
    }
    orig(plant, ev);
}

static void Hooked_PlantDamageA(void* plant, void* ev) {
    PlantDamageWithInvincible(plant, ev, g_origPlantDamageA);
}

static void Hooked_PlantDamageB(void* plant, void* ev) {
    PlantDamageWithInvincible(plant, ev, g_origPlantDamageB);
}

// 重叠种植：0x24c7ca8 是种植合法性检查（返回错误码，0 = 可种；格子已被占用时返回 0x4f）。
// 开着 overlap 时把 0x4f 视为可种（其它错误码不动），后续 0x3a9f380 会继续走 0x3a9fa94 -> 创建流程。
static int Hooked_PlantCheck(void* a0, void* a1, void* a2, void* a3, int a4, int a5) {
    int rc = g_origPlantCheck ? g_origPlantCheck(a0, a1, a2, a3, a4, a5) : -1;
    if (g_overlap.load() && rc == 0x4f) return 0;
    return rc;
}

// ---- 4.3.42 CheckHacked 0x5b20c08：签名哈希白名单比对（1=篡改），恒返回 0 ----
static int Hooked_AntiHack() {
    return 0;
}

// ---- 战斗加速：TimeMgr SetTimeScale Lua 绑定 0x58910fc（写 TimeMgr +0x38 float）----
static int Hooked_SetTimeScale(void* luaState) {
    int sp = g_speed.load();
    int rc = g_origSetTimeScale ? g_origSetTimeScale(luaState) : 0;
    if (sp > 1 && luaState && g_toluaToUserType) {
        void* self = g_toluaToUserType(luaState, 1, nullptr);
        if (self) {
            g_reenter.store(true);
            SafeWriteF32(self, 0x38, static_cast<float>(sp));
            g_reenter.store(false);
        }
    }
    return rc;
}

// ---- 战斗加速：TimeMgr::Update 0x464685c（x0=TimeMgr）实际每帧把实时 dt 乘以 +0x38 后累加游戏时钟 ----
static std::atomic<bool> g_savedTimeScale{false};
static float g_savedTimeScaleValue = 0.0f;
static void Hooked_TimeUpdate(void* self) {
    int sp = g_speed.load();
    if (self) {
        if (sp > 1) {
            if (!g_savedTimeScale.load()) {
                g_savedTimeScaleValue = SafeReadF32(self, 0x38, 0.0f);
                g_savedTimeScale.store(true);
            }
            SafeWriteF32(self, 0x38, static_cast<float>(sp));
        } else if (g_savedTimeScale.load()) {
            SafeWriteF32(self, 0x38, g_savedTimeScaleValue);
            g_savedTimeScale.store(false);
        }
    }
    if (g_origTimeUpdate) g_origTimeUpdate(self);
}

static const struct HookSlotDef {
    const char* tag;
    uintptr_t rva;
    uint32_t expectInsn;
    void* hookFn;
    void** origPtr;
} kSlots[] = {
    {"sun_set",        0x24af720, 0xa9bd7bfd, (void*)Hooked_SunSet,            (void**)&g_origSunSet},
    {"set_cooldown",   0x57d47dc, 0xd10143ff, (void*)Hooked_SetCooldown,        (void**)&g_origSetCooldown},
    {"get_packet_cd",  0x57d4784, 0xa9be7bfd, (void*)Hooked_GetPacketCd,        (void**)&g_origGetPacketCd},
    {"get_start_cd",   0x57d4898, 0xa9be7bfd, (void*)Hooked_GetStartCd,         (void**)&g_origGetStartCd},
    {"set_start_cd",   0x57d48f0, 0xd10143ff, (void*)Hooked_SetStartCd,         (void**)&g_origSetStartCd},
    {"cd_start_real",  0x459420c, 0xd10143ff, (void*)Hooked_CdStartReal,        (void**)&g_origCdStartReal},
    {"cd_ready",       0x45944cc, 0xa9be7bfd, (void*)Hooked_CdReady,            (void**)&g_origCdReady},
    {"collectable_upd",0x35fdd34, 0xa9be7bfd, (void*)Hooked_CollectableUpdate,  (void**)&g_origCollectableUpdate},
    {"collectable_base",0x35eed6c,0xa9bd7bfd, (void*)Hooked_BaseCollectableUpdate, (void**)&g_origBaseCollect},
    {"plant_damage_a", 0x3a5271c, 0x6db82beb, (void*)Hooked_PlantDamageA,      (void**)&g_origPlantDamageA},
    {"plant_damage_b", 0x3a53c3c, 0x6db82beb, (void*)Hooked_PlantDamageB,      (void**)&g_origPlantDamageB},
    {"overlap_check",  0x24c7ca8, 0xd10283ff, (void*)Hooked_PlantCheck,      (void**)&g_origPlantCheck},
    {"set_time_scale", 0x58910fc, 0xd10143ff, (void*)Hooked_SetTimeScale,       (void**)&g_origSetTimeScale},
    {"time_update",    0x464685c, 0xd10143ff, (void*)Hooked_TimeUpdate,         (void**)&g_origTimeUpdate},
    {"anti_hack",      0x5b20c08, 0xa9be7bfd, (void*)Hooked_AntiHack,           (void**)&g_origAntiHack},
};
static const int kSlotsCount = sizeof(kSlots) / sizeof(kSlots[0]);
static bool g_slotDead[32];
static std::atomic<int> g_installedCount{0};

static bool HookSlotInstall(const HookSlotDef& s) {
    if (s.origPtr && *s.origPtr) return true;
    return HookAtRva(s.tag, s.rva, s.expectInsn, s.hookFn, s.origPtr);
}

static int InstallBattleHooks() {
    int ok = 0, dead = 0;
    for (int i = 0; i < kSlotsCount && i < 32; ++i) {
        if (g_slotDead[i]) { ++dead; continue; }
        g_lastFatal = false;
        if (HookSlotInstall(kSlots[i])) {
            ++ok;
        } else if (g_lastFatal) {
            g_slotDead[i] = true;
            LOGW(TPL_LOG " slot[%d] %s 已熔断", i, kSlots[i].tag);
        }
    }
    LOGI(TPL_LOG " install pass: ok=%d dead=%d/%d", ok, dead, kSlotsCount);
    if (ok > 0) g_anyHooked.store(true);
    return ok;
}

static void ResolveToluaAfterLib();
static bool AnyFeatureOn() {
    return g_sun.load() || g_noCd.load() || g_autoCollect.load() || g_invincible.load()
        || g_overlap.load() || g_speed.load() > 1;
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    ResolveToluaAfterLib();
    if (!AnyFeatureOn()) return;
    if (g_installedCount.load() >= kSlotsCount) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_installedCount.load() >= kSlotsCount) return;
    int n = InstallBattleHooks();
    if (n > g_installedCount.load()) g_installedCount.store(n);
}

static void ResolveToluaAfterLib() {
    if (g_toluaToUserType) return;
    void* h = dlopen(TPL_TARGET_LIB, RTLD_NOW | RTLD_NOLOAD);
    if (h) g_toluaToUserType = reinterpret_cast<ToluaToUserType_t>(dlsym(h, "tolua_tousertype"));
    LOGI(TPL_LOG " tolua_tousertype %s", g_toluaToUserType ? "resolved" : "missing");
    if (!g_collectDispatch) g_collectDispatch = reinterpret_cast<void(*)(void*)>(FileOffToVa(TPL_TARGET_LIB, 0x35ef488));
}

static void* WatchThread(void*) {
    while (!g_libReady.load()) {
        if (isLibraryLoaded(TPL_TARGET_LIB)) {
            InstallFaultGuard();
            g_libReady.store(true);
            LOGI(TPL_LOG " libSrc mapped (4.3.42 single variant)");
            break;
        }
        usleep(1000);
    }
    ResolveToluaAfterLib();
    // anti_hack 必须尽早装：CheckHacked 在首帧前就调用，返回 1 会触发崩溃。
    for (int i = 0; i < 200 && !g_antiHackHooked.load(); ++i) {
        std::lock_guard<std::mutex> lk(g_installMutex);
        if (g_antiHackHooked.load()) break;
        if (HookAtRva("anti_hack", 0x5b20c08, 0xa9be7bfd, (void*)Hooked_AntiHack, (void**)&g_origAntiHack)) {
            g_antiHackHooked.store(true);
            LOGI(TPL_LOG " anti_hack armed @rva 0x5b20c08");
            break;
        }
        usleep(1000);
    }
    for (;;) {
        if (AnyFeatureOn()) SyncHooks();
        if (g_sun.load()) {
            uintptr_t b = g_boardAddr.load();
            if (b) ForceSun9000(reinterpret_cast<void*>(b));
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
Java_com_starry_magic_zwdzjs2dz_Zwdzjs2DzHooks_nativeSync(JNIEnv* env, jclass cls,
        jint sun, jint cd, jint autoCollect, jint invincible, jint overlap, jint speed) {
    (void)env; (void)cls;
    bool s = sun != 0, c = cd != 0, a = autoCollect != 0, v = invincible != 0, o = overlap != 0;
    if (speed < 0) speed = 0; if (speed > 10) speed = 10;
    bool changed = (g_sun.load() != s) || (g_noCd.load() != c) || (g_autoCollect.load() != a)
        || (g_invincible.load() != v) || (g_overlap.load() != o) || (g_speed.load() != speed);
    g_sun.store(s); g_noCd.store(c); g_autoCollect.store(a);
    g_invincible.store(v); g_overlap.store(o); g_speed.store(speed);
    if (changed) LOGI(TPL_LOG " state sun=%d cd=%d auto=%d inv=%d overlap=%d speed=%d",
                      s ? 1 : 0, c ? 1 : 0, a ? 1 : 0, v ? 1 : 0, o ? 1 : 0, speed);
    if (g_libReady.load() && AnyFeatureOn()) SyncHooks();
}
