// ============================================================================
//  植物大战僵尸2 4.3.2 TapTap — 星光版私有 native hook（libzwdzjs2_hook.so）
//  挂点由 4.3.2 libSrc.so（APK b4597f68... / 热更 77b58d1f...）静态分析确定，序言逐一校验。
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

#define TPL_LOG "[Zwdzjs2]"
#define TPL_TARGET_LIB "libSrc.so"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Zwdzjs2", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Zwdzjs2", __VA_ARGS__)

static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_sun{false};
static std::atomic<bool> g_noCd{false};
static std::atomic<bool> g_antiHackHooked{false};
static std::atomic<bool> g_reenter{false};
static std::atomic<bool> g_variantFiles{false};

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

enum : size_t {
    kOffSunEncoded = 0x32c,
    kOffSunSeed = 0x330,
    kOffLuaCdA = 0x38,
    kOffLuaCdB = 0x3c,
    kOffCdEnd = 0x1b4,
    kOffCdAux = 0x1b8,
    kOffCdFlag = 0x260,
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

static bool IsHotUpdatedLibMapped() {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[768];
    bool files = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strstr(line, "libSrc.so") && std::strstr(line, "/files/libSrc.so")) { files = true; break; }
    }
    std::fclose(fp);
    return files;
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

// ---- 开关语义 ----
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

static void ClearLuaCooldown(void* luaState) {
    if (!g_noCd.load() || !luaState || !g_toluaToUserType) return;
    void* self = g_toluaToUserType(luaState, 1, nullptr);
    if (!self) return;
    SafeWriteI32(self, kOffLuaCdA, 0);
    SafeWriteI32(self, kOffLuaCdB, 0);
}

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

static int Hooked_SetStartCd(void* luaState) {
    ClearLuaCooldown(luaState);
    return g_origSetStartCd ? g_origSetStartCd(luaState) : 0;
}

// 4.3.2 SeedPacket vtable slot 41：启动冷却后清 0x1b4 / 0x1b8。
static void Hooked_CdStartReal(void* self) {
    if (g_origCdStartReal) g_origCdStartReal(self);
    if (!g_noCd.load() || !self) return;
    SafeWriteI32(self, kOffCdEnd, 0);
    SafeWriteU8(self, kOffCdAux, 0);
}

// 4.3.2 SeedPacket vtable slot 42：冷却检查（now >= 0x1b4 时进入 ready 状态）。
static void Hooked_CdReady(void* self) {
    if (g_noCd.load() && self && !g_reenter.load()) {
        g_reenter.store(true);
        SafeWriteI32(self, kOffCdEnd, 0);
        SafeWriteU8(self, kOffCdFlag, 0);
        g_reenter.store(false);
    }
    if (g_origCdReady) g_origCdReady(self);
}

// 4.3.2 anti_hack（APK 0x5b18bb0 / 热更 0x5b1aad4）：读 PackageInfo.signatures 校验；恒返回 0。
static int Hooked_AntiHack() {
    return 0;
}

static const struct HookSlotDef {
    const char* tag;
    uintptr_t rva;
    uint32_t expectInsn;
    void* hookFn;
    void** origPtr;
} kSlotsApk[] = {
    {"set_cooldown", 0x57cc09c, 0xd10143ff, (void*)Hooked_SetCooldown, (void**)&g_origSetCooldown},
    {"get_packet_cd", 0x57cc044, 0xa9be7bfd, (void*)Hooked_GetPacketCd, (void**)&g_origGetPacketCd},
    {"get_start_cd", 0x57cc158, 0xa9be7bfd, (void*)Hooked_GetStartCd, (void**)&g_origGetStartCd},
    {"set_start_cd", 0x57cc1b0, 0xd10143ff, (void*)Hooked_SetStartCd, (void**)&g_origSetStartCd},
    {"cd_start_real", 0x458c9e8, 0xd10143ff, (void*)Hooked_CdStartReal, (void**)&g_origCdStartReal},
    {"cd_ready", 0x458cca8, 0xa9be7bfd, (void*)Hooked_CdReady, (void**)&g_origCdReady},
    {"board_draw", 0x24d9d84, 0xa914fbfd, (void*)Hooked_BoardDraw, (void**)&g_origBoardDraw},
};
static const struct HookSlotDef kSlotsFiles[] = {
    {"set_cooldown", 0x57cdf9c, 0xd10143ff, (void*)Hooked_SetCooldown, (void**)&g_origSetCooldown},
    {"get_packet_cd", 0x57cdf44, 0xa9be7bfd, (void*)Hooked_GetPacketCd, (void**)&g_origGetPacketCd},
    {"get_start_cd", 0x57ce058, 0xa9be7bfd, (void*)Hooked_GetStartCd, (void**)&g_origGetStartCd},
    {"set_start_cd", 0x57ce0b0, 0xd10143ff, (void*)Hooked_SetStartCd, (void**)&g_origSetStartCd},
    {"cd_start_real", 0x458e5a0, 0xd10143ff, (void*)Hooked_CdStartReal, (void**)&g_origCdStartReal},
    {"cd_ready", 0x458e860, 0xa9be7bfd, (void*)Hooked_CdReady, (void**)&g_origCdReady},
    {"board_draw", 0x24da17c, 0xa914fbfd, (void*)Hooked_BoardDraw, (void**)&g_origBoardDraw},
};
static const HookSlotDef* ActiveSlots() { return g_variantFiles.load() ? kSlotsFiles : kSlotsApk; }
static const int kSlotsCount = 7;
static bool g_slotDead[32];
static std::atomic<int> g_installedCount{0};

static bool HookSlotInstall(const HookSlotDef& s) {
    if (s.origPtr && *s.origPtr) return true;
    return HookAtRva(s.tag, s.rva, s.expectInsn, s.hookFn, s.origPtr);
}

static int InstallBattleHooks() {
    const HookSlotDef* slots = ActiveSlots();
    int ok = 0, dead = 0;
    for (int i = 0; i < kSlotsCount && i < 32; ++i) {
        if (g_slotDead[i]) { ++dead; continue; }
        g_lastFatal = false;
        if (HookSlotInstall(slots[i])) {
            ++ok;
        } else if (g_lastFatal) {
            g_slotDead[i] = true;
            LOGW(TPL_LOG " slot[%d] %s 已熔断", i, slots[i].tag);
        }
    }
    LOGI(TPL_LOG " install pass: ok=%d dead=%d/%d", ok, dead, kSlotsCount);
    if (ok > 0) g_anyHooked.store(true);
    return ok;
}

static void ResolveToluaAfterLib();
static bool AnyFeatureOn() { return g_sun.load() || g_noCd.load(); }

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

static bool InstallAntiHackOnce() {
    if (g_antiHackHooked.load()) return true;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_antiHackHooked.load()) return true;
    g_lastFatal = false;
    uintptr_t rva = g_variantFiles.load() ? 0x5b1aad4 : 0x5b18bb0;
    if (!HookAtRva("anti_hack", rva, 0xa9be7bfd, (void*)Hooked_AntiHack, (void**)&g_origAntiHack)) {
        LOGW(TPL_LOG " anti_hack not installed (retry)");
        return false;
    }
    g_antiHackHooked.store(true);
    LOGI(TPL_LOG " anti_hack armed @rva 0x%lx", (unsigned long)rva);
    return true;
}

static void ResolveToluaAfterLib() {
    if (g_toluaToUserType) return;
    void* h = dlopen(TPL_TARGET_LIB, RTLD_NOW | RTLD_NOLOAD);
    if (h) g_toluaToUserType = reinterpret_cast<ToluaToUserType_t>(dlsym(h, "tolua_tousertype"));
    if (!g_toluaToUserType) g_toluaToUserType = reinterpret_cast<ToluaToUserType_t>(FileOffToVa(TPL_TARGET_LIB, g_variantFiles.load() ? 0x5732830 : 0x5730930));
    LOGI(TPL_LOG " tolua_tousertype %s", g_toluaToUserType ? "resolved" : "missing");
}

static void* WatchThread(void*) {
    while (!g_libReady.load()) {
        if (isLibraryLoaded(TPL_TARGET_LIB)) {
            g_variantFiles.store(IsHotUpdatedLibMapped());
            InstallFaultGuard();
            g_libReady.store(true);
            LOGI(TPL_LOG " libSrc mapped variant=%s", g_variantFiles.load() ? "hot-files" : "apk");
            break;
        }
        usleep(1000);
    }
    while (!g_antiHackHooked.load()) {
        if (!InstallAntiHackOnce()) usleep(1000);
    }
    ResolveToluaAfterLib();
    for (;;) {
        if (AnyFeatureOn()) SyncHooks();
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
Java_com_starry_magic_zwdzjs2_Zwdzjs2Hooks_nativeSync(JNIEnv* env, jclass cls, jint sun, jint cd) {
    (void)env; (void)cls;
    bool s = sun != 0, c = cd != 0;
    bool changed = (g_sun.load() != s) || (g_noCd.load() != c);
    g_sun.store(s);
    g_noCd.store(c);
    if (changed) LOGI(TPL_LOG " state sun=%d cd=%d", s ? 1 : 0, c ? 1 : 0);
    if (g_libReady.load()) {
        if (!g_antiHackHooked.load()) InstallAntiHackOnce();
        if (AnyFeatureOn()) SyncHooks();
    }
}
