// ============================================================================
// 火力苏打 1.42.2327580 (com.xd.t3game) — 星光版私有 native hook
// slot3 透视显敌 3 桩：site 0x17585e0 → fec0 / 0x24274e8 → fd50 / 0x24283a8 → f980
// 语义按 10_docs/火力苏打/火力苏打_1.42.2327580_斌哥抓点.md §9（ctx 数值来自 wb_ctx.bin）
// ============================================================================
#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <sys/uio.h>
#include <sys/syscall.h>
#include "dobby.h"
#include "HlsdTrack.h"

#define LOG_TAG "Hlsd"
#define TPL_LOG "[Hlsd]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

namespace {

std::atomic<int> g_part{0};   // 0 关 / 1 胸 / 2 腹 / 3 腰胯 / 4 腿 / 5 头部 / 6 随机
std::atomic<int> g_esp{0};    // 0 关 / 1 开
std::atomic<int> g_depth{0};  // WB counter（sub_40002B006808）的等价物

typedef uint64_t (*Fn3)(uint64_t, uint64_t, uint64_t);
static Fn3 g_orig_fec0 = nullptr;
static Fn3 g_orig_fd50 = nullptr;
static Fn3 g_orig_f980 = nullptr;
static uintptr_t g_base = 0;

// wb_ctx.bin 里 ctx 函数指针 - libil2cpp base(0x400023c00000)
static const uintptr_t RVA_241d93c = 0x241d93cULL; // ctx[7920] 0x1ef0
static const uintptr_t RVA_1812a20 = 0x1812a20ULL; // ctx[7944] 0x1f08
static const uintptr_t RVA_17e9c90 = 0x17e9c90ULL; // ctx[7952] 0x1f10
static const uintptr_t RVA_182527c = 0x182527cULL; // ctx[7960] 0x1f18
static const uintptr_t RVA_17e8848 = 0x17e8848ULL; // ctx[7984] 0x1f30
static const uintptr_t RVA_17593ec = 0x17593ecULL; // ctx[8056] 0x1f78
static const uintptr_t RVA_2425d44 = 0x2425d44ULL; // ctx[8016] 0x1f50
static const uintptr_t RVA_2428b80 = 0x2428b80ULL; // ctx[8032] 0x1f60
static const uintptr_t RVA_242cf1c = 0x242cf1cULL; // ctx[8040] 0x1f68
static const uintptr_t RVA_242cf40 = 0x242cf40ULL; // ctx[8048] 0x1f70

static const uintptr_t SITE_FEC0 = 0x17585e0ULL;
static const uintptr_t SITE_FD50 = 0x24274e8ULL;
static const uintptr_t SITE_F980 = 0x24283a8ULL;

static inline bool vptr(uint64_t p) {
    uint64_t q = p & 0x00FFFFFFFFFFFFFFULL;
    return q >= 65537ULL && (q - 65537ULL) < 0x7FFFFFFEFFFFULL;
}

// WB 的 process_vm_readv(270) 安全读等价物（读自己进程）
static bool safe_read(uint64_t addr, void* dst, size_t len) {
    struct iovec local;
    local.iov_base = dst;
    local.iov_len = len;
    struct iovec remote;
    remote.iov_base = (void*)addr;
    remote.iov_len = len;
    long r = syscall(270, getpid(), &local, 1, &remote, 1, 0);
    return r == (long)len;
}

static inline uint64_t Fn(uintptr_t rva, uint64_t a, uint64_t b, uint64_t c) {
    Fn3 f = (Fn3)(g_base + rva);
    return f(a, b, c);
}

// ---- sub_40002AF81B50(ctx, &v17, &v16, 0) 的等价物 ----
static bool Sub81B50(uint64_t* outObj, int32_t* outInt) {
    uint64_t v9 = Fn(RVA_241d93c, 0, 0, 0);       // ctx[7920](0)
    if (!vptr(v9)) return false;
    uint64_t v10 = v9 + 0x88ULL;                   // *(int*)(ctx+7680) = 0x88
    uint64_t v13 = 0;
    if (!safe_read(v10, &v13, 8)) return false;
    if (!vptr(v13)) return false;
    uint64_t v14 = v13 + 0x1a0ULL;                 // *(int*)(ctx+7688) = 0x1a0
    uint64_t v17 = 0;
    if (!safe_read(v14, &v17, 8)) return false;
    if (!vptr(v17) || v17 == 0) return false;
    if ((Fn(RVA_1812a20, v17, 0, 0) & 1) == 0) return false;
    uint64_t v18 = Fn(RVA_17e8848, v17, 0, 0);
    if (!vptr(v18)) return false;
    uint64_t v19 = v18 + 0x18ULL;                  // *(int*)(ctx+7704) = 0x18
    int32_t v33 = 0;
    if (!safe_read(v19, &v33, 4)) return false;
    *outObj = v17;
    *outInt = v33;
    return true;
}

// ---- sub_40002AF86840(ctx, a2) 的等价物 ----
static bool Pred86840(uint64_t a2) {
    uint64_t v17 = 0;
    int32_t v16 = 0;
    if (!Sub81B50(&v17, &v16)) return false;
    if (v17 == a2) return false;
    if ((Fn(RVA_1812a20, a2, 0, 0) & 1) == 0) return false;
    uint64_t v6 = Fn(RVA_17e8848, a2, 0, 0);
    if (!vptr(v6)) return false;
    int32_t v15 = v16;
    uint64_t v7 = v6 + 0x18ULL;                    // *(int*)(ctx+7704) = 0x18
    if (v7 != 0) {
        int32_t tmp = v16;
        if (safe_read(v7, &tmp, 4)) v15 = tmp;
    }
    if (v15 == v16) return false;
    uint64_t v11 = Fn(RVA_17e9c90, a2, 0, 0);
    uint64_t v14 = Fn(RVA_182527c, a2, 0, 0);
    return (((v11 | v14) ^ 1ULL) & 1ULL) != 0;
}

// ---- site 0x17585e0 ← 0x40002af7fec0(a1,a2,a3) ----
static uint64_t Hook_fec0(uint64_t a1, uint64_t a2, uint64_t a3) {
    g_orig_fec0(a1, a2, a3);
    if (g_esp.load(std::memory_order_relaxed) == 0) return 0;
    if (vptr(a1) && Pred86840(a2)) {
        *(volatile uint8_t*)(a1 + 0x188ULL) = 1;
        *(volatile uint8_t*)(a1 + 0x189ULL) = 0;
        return Fn(RVA_17593ec, a1, 0, 0);
    }
    return 1;
}

// ---- site 0x24274e8 ← 0x40002af7fd50(a1,a2:char,a3) ----
static uint64_t Hook_fd50(uint64_t a1, uint64_t a2, uint64_t a3) {
    uint64_t a2v = a2 & 1ULL;
    if (g_depth.load(std::memory_order_relaxed) >= 1
            && g_esp.load(std::memory_order_relaxed) == 1 && vptr(a1)) {
        *(volatile uint8_t*)(a1 + 0x30cULL) = 1;
        *(volatile uint8_t*)(a1 + 0x30dULL) = 1;
        *(volatile uint8_t*)(a1 + 0x30eULL) = 1;
        a2v = 1;
    }
    return g_orig_fd50(a1, a2v, a3);
}

// ---- site 0x24283a8 ← 0x40002af7f980(a1,a2,a3) ----
static uint64_t Hook_f980(uint64_t a1, uint64_t a2, uint64_t a3) {
    if (!vptr(a1)) return g_orig_f980(a1, a2, a3);
    if (g_esp.load(std::memory_order_relaxed) == 1) {
        if (Pred86840(a2)) {
            g_depth.fetch_add(1);
            g_orig_f980(a1, a2, a3);
            g_depth.fetch_sub(1);
            *(volatile uint8_t*)(a1 + 0x30cULL) = 1;
            *(volatile uint8_t*)(a1 + 0x30dULL) = 1;
            *(volatile uint8_t*)(a1 + 0x30eULL) = 1;
            Fn(RVA_2425d44, a1, 0, 0);
            Fn(RVA_2428b80, a1, a2, 0);
            g_depth.fetch_add(1);
            Fn(RVA_242cf1c, a1, 0, 0);
            g_depth.fetch_sub(1);
            return a1;
        }
    } else {
        // WB: ctx[40] 冷却时间戳分支；ctx[40]==0 时直接走原函数
        return g_orig_f980(a1, a2, a3);
    }
    // 公共分支：读 a1+0x30c，为 1 时清 0x30c/0x30e 并刷新
    uint8_t v30 = 0;
    if (!safe_read(a1 + 0x30cULL, &v30, 1)) v30 = 0;
    if (!v30) return g_orig_f980(a1, a2, a3);
    *(volatile uint8_t*)(a1 + 0x30cULL) = 0;
    *(volatile uint8_t*)(a1 + 0x30eULL) = 0;
    Fn(RVA_242cf40, a1, 0, 0);
    Fn(RVA_2425d44, a1, 1, 0);
    return g_orig_f980(a1, a2, a3);
}

static bool find_lib_base(const char* name, uintptr_t* out) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return false;
    char line[768];
    bool found = false;
    uintptr_t best = 0;
    uintptr_t execBest = 0;
    size_t nl = strlen(name);
    while (fgets(line, sizeof(line), fp)) {
        const char* p = strstr(line, name);
        if (!p) continue;
        if (p > line && p[-1] != '/') continue;
        const char* e = p + nl;
        if (!(*e == 0 || *e == '\n' || *e == '\r' || *e == ' ' || *e == '\t')) continue;
        unsigned long s = 0, en = 0, off = 0;
        char perm[8] = {0};
        if (sscanf(line, "%lx-%lx %7s %lx", &s, &en, perm, &off) != 4) continue;
        if (off == 0) {
            if (!found) { best = (uintptr_t)s; found = true; }
            if (strchr(perm, 'x') && !execBest) execBest = (uintptr_t)s;
        }
    }
    fclose(fp);
    if (found && out) *out = execBest ? execBest : best;
    return found;
}

static void install_slot3() {
    if (g_base == 0) return;
    int rc0 = DobbyHook((void*)(g_base + SITE_FEC0), (void*)Hook_fec0, (void**)&g_orig_fec0);
    int rc1 = DobbyHook((void*)(g_base + SITE_FD50), (void*)Hook_fd50, (void**)&g_orig_fd50);
    int rc2 = DobbyHook((void*)(g_base + SITE_F980), (void*)Hook_f980, (void**)&g_orig_f980);
    LOGI(TPL_LOG " slot3 install rc=%d,%d,%d orig=%p,%p,%p base=%p",
         rc0, rc1, rc2, (void*)g_orig_fec0, (void*)g_orig_fd50, (void*)g_orig_f980, (void*)g_base);
}

} // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    LOGI(TPL_LOG " hook so loaded (slot3+tracking core port)");
    uintptr_t base = 0;
    if (find_lib_base("libil2cpp.so", &base)) {
        g_base = base;
        install_slot3();
        hlsd_track::install_core(base);
    } else {
        LOGW(TPL_LOG " libil2cpp base not found");
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_hlsd_HlsdHooks_nativeSync(JNIEnv* env, jclass cls, jint part, jint esp) {
    (void)env; (void)cls;
    int p = (int)part; if (p < 0) p = 0; if (p > 6) p = 6;
    g_part.store(p);
    g_esp.store(esp != 0 ? 1 : 0);
    hlsd_track::sync(p, esp != 0 ? 1 : 0);
    LOGI(TPL_LOG " state part=%d esp=%d", p, esp != 0 ? 1 : 0);
}
