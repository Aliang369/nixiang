/* 现代战舰 xdzj 私有「快速装填」实现（仅正式构建，不含任何诊断探针）。
 * 绑定 lib/arm64-v8a/libil2cpp.so SHA-256:
 * 8e72bb4aecc55da98268629ba49ffc6e61ba1648883e25152fda1dbc2be702a1
 * 坐标系：RVA = ELF p_vaddr（首段 PT_LOAD p_vaddr=0），load_bias = libil2cpp.so 最低映射起点。
 * 机制：在 Weapon 每帧装填计时方法（0x384f3e0）中，仅对本地玩家自己非 Bot 单位武器、
 * 确实处于装填状态（就绪 ObscuredBool 为 false 且进度在 [0,1)）时调用游戏原生完成函数（0x3850080）。
 * 不直写任何 Obscured* 字段，不改 CanFire 门禁；原函数路径始终保留必要副作用。
 */
#include "XdzjMod.h"
#include "Dobby/dobby.h"

#include <android/log.h>
#include <atomic>
#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <unistd.h>

#define LOG_TAG "Xdzj"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "[Xdzj] " __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "[Xdzj] " __VA_ARGS__)

static constexpr uintptr_t kRvaTick = 0x384f3e0;
static constexpr uintptr_t kRvaComplete = 0x3850080;
static constexpr uintptr_t kRvaObBool = 0x34b2498;
static constexpr uintptr_t kRvaUnitLocal = 0x3effc58;

static constexpr size_t kOffWeaponData = 0x78;
static constexpr size_t kOffAmmoList = 0x1e0;
static constexpr size_t kOffProgress = 0x274;
static constexpr size_t kOffReadyLo = 0x28c;
static constexpr size_t kOffReadyHi = 0x294;
static constexpr size_t kOffUnit = 0x2e0;

using TickFn = void (*)(void* self, float dt, void* mi);
using CompleteFn = void (*)(void* self, void* mi);
using ObBoolFn = bool (*)(uint64_t lo, uint32_t hi, void* mi);
using UnitFn = bool (*)(void* unit, void* mi);

static std::atomic<bool> g_armed{false};
static std::atomic<int> g_installState{0};
static pthread_mutex_t g_installMutex = PTHREAD_MUTEX_INITIALIZER;
static TickFn g_origTick = nullptr;
static CompleteFn g_fnComplete = nullptr;
static ObBoolFn g_fnObBool = nullptr;
static UnitFn g_fnUnitLocal = nullptr;
static thread_local bool t_inHook = false;

struct SigSave { int sig; struct sigaction old; };
static SigSave g_sigs[2];
static int g_sigCount = 0;
static stack_t g_altStack = {nullptr, 0, 0};
static bool g_altStackOn = false;
static thread_local sigjmp_buf t_jmp;
static thread_local volatile sig_atomic_t t_guard = 0;

static void OnGuardSig(int sig, siginfo_t*, void*) {
    if (t_guard) {
        t_guard = 0;
        siglongjmp(t_jmp, 1);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void SetupGuard() {
    stack_t ss;
    memset(&ss, 0, sizeof(ss));
    ss.ss_sp = malloc(64 * 1024);
    ss.ss_size = 64 * 1024;
    if (ss.ss_sp && sigaltstack(&ss, nullptr) == 0) {
        g_altStack = ss;
        g_altStackOn = true;
    }
    const int list[2] = {SIGSEGV, SIGBUS};
    for (int i = 0; i < 2; i++) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = OnGuardSig;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&sa.sa_mask);
        if (sigaction(list[i], &sa, &g_sigs[i].old) == 0) {
            g_sigs[i].sig = list[i];
            g_sigCount++;
        }
    }
}

static void TeardownGuard() {
    for (int i = 0; i < g_sigCount; i++) {
        sigaction(g_sigs[i].sig, &g_sigs[i].old, nullptr);
    }
    g_sigCount = 0;
    if (g_altStackOn) {
        stack_t dis;
        dis.ss_flags = SS_DISABLE;
        sigaltstack(&dis, nullptr);
        free(g_altStack.ss_sp);
        g_altStackOn = false;
    }
}

template <typename F>
static bool RunGuarded(F fn) {
    bool ok = false;
    t_guard = 1;
    if (sigsetjmp(t_jmp, 1) == 0) {
        fn();
        ok = true;
    }
    t_guard = 0;
    return ok;
}

static uintptr_t GetIl2Base() {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return 0;
    char line[512];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (!strstr(line, "libil2cpp_placeholder") && !strstr(line, "libil2cpp.so")) continue;
        unsigned long long s = 0;
        if (sscanf(line, "%llx", &s) == 1 && s != 0 && (base == 0 || (uintptr_t)s < base)) {
            base = (uintptr_t)s;
        }
    }
    fclose(fp);
    return base;
}

static bool MappedReadable(uintptr_t addr, size_t len) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return false;
    char line[512];
    bool ok = false;
    while (fgets(line, sizeof(line), fp)) {
        unsigned long long s = 0, e = 0;
        char perm[8] = {0};
        if (sscanf(line, "%llx-%llx %7s", &s, &e, perm) != 3) continue;
        if (perm[0] == 'r' && addr >= (uintptr_t)s && addr + len <= (uintptr_t)e) {
            ok = true;
            break;
        }
    }
    fclose(fp);
    return ok;
}

static bool CheckBytes(uintptr_t base, uintptr_t rva, const uint8_t* want, size_t n) {
    uintptr_t addr = base + rva;
    if (!MappedReadable(addr, n)) return false;
    bool ok = false;
    RunGuarded([&]() {
        ok = (memcmp(reinterpret_cast<const void*>(addr), want, n) == 0);
    });
    return ok;
}

static bool OkPtr(uint64_t p) {
    return p >= 0x10000000ULL && p < 0x800000000000ULL;
}

static bool IsBotOrUnknown(void* unit) {
    if (!OkPtr(reinterpret_cast<uint64_t>(unit))) return true;
    uint64_t klass = 0, namep = 0;
    memcpy(&klass, unit, sizeof(klass));
    if (!OkPtr(klass)) return true;
    memcpy(&namep, reinterpret_cast<const void*>(klass + 0x10), sizeof(namep));
    if (!OkPtr(namep)) return true;
    char name[25];
    memset(name, 0, sizeof(name));
    for (int i = 0; i < 24; i++) {
        char c = 0;
        memcpy(&c, reinterpret_cast<const void*>(namep + i), 1);
        if (c == 0) break;
        if (c < 32 || c > 126) { name[0] = 0; break; }
        name[i] = c;
    }
    if (name[0] == 0) return true;
    return strstr(name, "Bot") != nullptr;
}

static void TryComplete(void* self) {
    if (!OkPtr(reinterpret_cast<uint64_t>(self))) return;

    float prog = 0.0f;
    memcpy(&prog, static_cast<const char*>(self) + kOffProgress, sizeof(prog));
    if (!(prog >= 0.0f && prog < 0.999f)) return;

    uint64_t lo = 0;
    uint32_t hi = 0;
    memcpy(&lo, static_cast<const char*>(self) + kOffReadyLo, sizeof(lo));
    memcpy(&hi, static_cast<const char*>(self) + kOffReadyHi, sizeof(hi));
    if ((g_fnObBool(lo, hi, nullptr) & 1) != 0) return;

    void* wdata = nullptr;
    void* ammoList = nullptr;
    void* unit = nullptr;
    memcpy(&wdata, static_cast<const char*>(self) + kOffWeaponData, sizeof(wdata));
    memcpy(&ammoList, static_cast<const char*>(self) + kOffAmmoList, sizeof(ammoList));
    memcpy(&unit, static_cast<const char*>(self) + kOffUnit, sizeof(unit));
    if (wdata == nullptr || ammoList == nullptr || unit == nullptr) return;
    if (IsBotOrUnknown(unit)) return;
    if (!(g_fnUnitLocal(unit, nullptr) & 1)) return;

    g_fnComplete(self, nullptr);
}

struct ReentryScope {
    explicit ReentryScope(bool& f) : ref(f) { ref = true; }
    ~ReentryScope() { ref = false; }
    bool& ref;
};

static void HookTick(void* self, float dt, void* mi) {
    TickFn orig = g_origTick;
    if (orig != nullptr && g_armed.load(std::memory_order_acquire) && Xdzj_GetFastReload() && !t_inHook) {
        ReentryScope scope(t_inHook);
        TryComplete(self);
    }
    if (orig != nullptr) orig(self, dt, mi);
}


void XdzjExtOnIl2CppReady() {
    pthread_mutex_lock(&g_installMutex);
    if (g_installState.load(std::memory_order_acquire) != 0) {
        pthread_mutex_unlock(&g_installMutex);
        return;
    }

    uintptr_t base = 0;
    for (int i = 0; i < 60 && base == 0; i++) {
        base = GetIl2Base();
        if (base == 0) usleep(500000);
    }
    if (base == 0) {
        LOGE("fastreload [hook] libil2cpp base not found");
        g_installState.store(-1, std::memory_order_release);
        pthread_mutex_unlock(&g_installMutex);
        return;
    }

    static const uint8_t hTick[16] = {0xff,0xc3,0x02,0xd1,0xe9,0x23,0x08,0x6d,0xfe,0x4b,0x00,0xf9,0xf4,0x4f,0x0a,0xa9};
    static const uint8_t hComp[8] = {0xff,0x83,0x03,0xd1,0xfe,0x57,0x0c,0xa9};
    static const uint8_t hBool[8] = {0xff,0x83,0x00,0xd1,0xfe,0x0b,0x00,0xf9};
    static const uint8_t hUnit[8] = {0xfe,0x0f,0x1e,0xf8,0xf4,0x4f,0x01,0xa9};

    bool rd = CheckBytes(base, kRvaTick, hTick, sizeof(hTick))
           && CheckBytes(base, kRvaComplete, hComp, sizeof(hComp))
           && CheckBytes(base, kRvaObBool, hBool, sizeof(hBool))
           && CheckBytes(base, kRvaUnitLocal, hUnit, sizeof(hUnit));

    LOGI("fastreload [hook] base=0x%llx entry=0x%llx rd=%d rva=0x%llx",
         (unsigned long long)base, (unsigned long long)(base + kRvaTick), rd ? 1 : 0,
         (unsigned long long)kRvaTick);

    if (!rd) {
        LOGE("fastreload [hook] prologue mismatch -> fail-closed, no hook installed");
        g_installState.store(-1, std::memory_order_release);
        pthread_mutex_unlock(&g_installMutex);
        return;
    }

    uintptr_t target = base + kRvaTick;
    void* origLocal = nullptr;
    int rc = -1;
    SetupGuard();
    bool okRun = RunGuarded([&]() {
        rc = DobbyHook(reinterpret_cast<void*>(target),
                       reinterpret_cast<void*>(&HookTick),
                       reinterpret_cast<void**>(&origLocal));
    });
    TeardownGuard();

    if (!okRun || rc != 0 || origLocal == nullptr) {
        g_origTick = nullptr;
        LOGE("fastreload [hook] install failed/fused okRun=%d rc=%d -> disabled", okRun ? 1 : 0, rc);
        g_installState.store(-1, std::memory_order_release);
        pthread_mutex_unlock(&g_installMutex);
        return;
    }

    g_fnComplete = reinterpret_cast<CompleteFn>(base + kRvaComplete);
    g_fnObBool = reinterpret_cast<ObBoolFn>(base + kRvaObBool);
    g_fnUnitLocal = reinterpret_cast<UnitFn>(base + kRvaUnitLocal);
    g_origTick = reinterpret_cast<TickFn>(origLocal);
    g_installState.store(1, std::memory_order_release);
    g_armed.store(true, std::memory_order_release);

    LOGI("fastreload [hook] DobbyHook rc=%d orig=%p", rc, origLocal);
    LOGI("fastreload [hook] armed entry=0x%llx path=nativeComplete", (unsigned long long)kRvaTick);
    LOGI("fastreload SELFCHECK base=0x%llx rd=1 hook=1 path=nativeComplete defaultOff=1",
         (unsigned long long)base);
    pthread_mutex_unlock(&g_installMutex);
}
