// HlsdTrack.h — 火力苏打 1.42.2327580 追踪部位：按斌哥 WB 抓点 1:1 移植
// 依据：13_scratch/hlsd_capture/decomp.txt / decomp2.txt / wb_ctx.bin
#ifndef HLSD_TRACK_H
#define HLSD_TRACK_H
#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/uio.h>
#include <sys/syscall.h>
#include "dobby.h"

namespace hlsd_track {

// WB 的 16 字节 q 寄存器参数（单寄存器，不是 HFA）
typedef float f4 __attribute__((vector_size(16)));
struct Vec3 { float x, y, z; };
struct Vec4 { float x, y, z, w; };

static uintptr_t g_base = 0;
static std::atomic<int> g_part{0};
static std::atomic<int> g_esp{0};
alignas(16) static uint8_t g_ctx[8464] = {};

// WB 全局（匿名段 0x40002B01C5xx / 0x40002B03D3E0）的等价物
// 原实现经 sub_40002B006808(key) 取每线程地址；深度/方向缓存必须用 thread_local。
thread_local static int g_depth = 0;      // 0x40002B01C590 counter
thread_local static int g_depth2 = 0;     // 0x40002B01C5F0 counter
thread_local static Vec3 g_normDir{0.0f, 0.0f, 1.0f}; // 0x40002B01C5D0
thread_local static bool g_normValid = false;          // 0x40002B01C5B0
static int g_miss = 0;                    // 0x40002B03D3E0

template <typename T> static inline T& ctv(int off) { return *reinterpret_cast<T*>(g_ctx + off); }

// ctx 字段（wb_ctx.bin 抓取值 / 抓取时状态）
static constexpr int C_CD_TIME = 8280;      // u64
static constexpr int C_CD_VALID = 8288;     // int
static constexpr int C_CD_PART = 8292;      // int
static constexpr int C_CD_X = 8296;
static constexpr int C_CD_Y = 8300;
static constexpr int C_CD_Z = 8304;
static constexpr int C_AIM_TIME = 8312;     // u64
static constexpr int C_AIM_STATE = 8320;    // int
static constexpr int C_AIM_X = 8324;
static constexpr int C_AIM_Y = 8328;
static constexpr int C_AIM_Z = 8332;
static constexpr int C_LAST_OBJ = 8336;     // u64
static constexpr int C_AC_TIME = 8344;      // u64
static constexpr int C_AC_VALID = 8352;     // int
static constexpr int C_AC_X = 8356;
static constexpr int C_AC_Y = 8360;
static constexpr int C_AC_Z = 8364;
static constexpr int C_PART_CACHE = 8368;   // int
static constexpr int C_PART_TIME = 8376;    // u64
static constexpr int C_PRNG = 8384;         // u64
static constexpr int C_W = 8392;            // 5 ints
static constexpr int C_ADJ = 8412;          // float 0.11
static constexpr int C_FRAC = 8416;         // 11 floats

// 字段偏移表（ctx[7680..7764] 的抓取值）
static constexpr uint32_t OFF_OBJ = 0x88;
static constexpr uint32_t OFF_A = 0xd0;
static constexpr uint32_t OFF_B = 0x1a0;
static constexpr uint32_t OFF_FLAG = 0x206;
static constexpr uint32_t OFF_18 = 0x18;
static constexpr uint32_t OFF_1C = 0x1c;
static constexpr uint32_t OFF_24 = 0x24;
static constexpr uint32_t OFF_28 = 0x28;
static constexpr uint32_t OFF_50 = 0x50;

// libil2cpp RVA（= wb_ctx 抓取指针 - 0x400023c00000）
static constexpr uintptr_t R_155F634 = 0x155f634;
static constexpr uintptr_t R_155FA88 = 0x155fa88;
static constexpr uintptr_t R_16D683C = 0x16d683c;
static constexpr uintptr_t R_16D68C4 = 0x16d68c4;
static constexpr uintptr_t R_1812A20 = 0x1812a20;
static constexpr uintptr_t R_17E9C90 = 0x17e9c90;
static constexpr uintptr_t R_182527C = 0x182527c;
static constexpr uintptr_t R_1822A3C = 0x1822a3c;
static constexpr uintptr_t R_17E836C = 0x17e836c;
static constexpr uintptr_t R_17E8848 = 0x17e8848;
static constexpr uintptr_t R_17E8FB0 = 0x17e8fb0;
static constexpr uintptr_t R_17E8D18 = 0x17e8d18;
static constexpr uintptr_t R_241D93C = 0x241d93c;
static constexpr uintptr_t R_4BB4208 = 0x4bb4208;
static constexpr uintptr_t R_170E7C8 = 0x170e7c8; // ctx[8064]
static constexpr uintptr_t R_1995A04 = 0x1995a04; // ctx[8080]
static constexpr uintptr_t R_4C124C8 = 0x4c124c8; // ctx[8088]

// 追踪组 18 桩 site RVA
static constexpr uintptr_t SITE_81790A = 0x170ad2cULL;
static constexpr uintptr_t SITE_81790B = 0x170f68cULL;
static constexpr uintptr_t SITE_83560A = 0x170f8b8ULL;
static constexpr uintptr_t SITE_83560B = 0x171014cULL;
static constexpr uintptr_t SITE_F120 = 0x1715a18ULL;
static constexpr uintptr_t SITE_7BF90 = 0x177c124ULL;
static constexpr uintptr_t SITE_CD40 = 0x177e480ULL;
static constexpr uintptr_t SITE_C2E0 = 0x177e730ULL;
static constexpr uintptr_t SITE_E9A0 = 0x17eaf10ULL;
static constexpr uintptr_t SITE_E6C0 = 0x17eb42cULL;
static constexpr uintptr_t SITE_86DA0A = 0x17eb5a4ULL;
static constexpr uintptr_t SITE_EAF0 = 0x17eb8a4ULL;
static constexpr uintptr_t SITE_EE40 = 0x17ebcecULL;
static constexpr uintptr_t SITE_86DA0B = 0x17ecc28ULL;
static constexpr uintptr_t SITE_DAA0 = 0x1954f0cULL;
static constexpr uintptr_t SITE_DF60 = 0x1956638ULL;
static constexpr uintptr_t SITE_C820 = 0x19e73dcULL;
static constexpr uintptr_t SITE_D6E0 = 0x19e90ccULL;

static inline bool is_ptr(uint64_t p) {
    uint64_t q = p & 0x00FFFFFFFFFFFFFFULL;
    return q >= 65537ULL && (q - 65537ULL) < 0x7FFFFFFEFFFFULL;
}
static inline bool rd(uint64_t addr, void* out, size_t len) {
    if (!addr) return false;
    struct iovec l{out, len}, r{(void*)(addr & 0x00FFFFFFFFFFFFFFULL), len};
    long n = syscall(270, getpid(), &l, 1, &r, 1, 0);
    return n == (long)len;
}
template <class T> static inline bool rdv(uint64_t a, T& v) { return rd(a, &v, sizeof(T)); }
static inline uint64_t NowNs() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}
static inline uint64_t Call0(uintptr_t rva) { return ((uint64_t(*)(void))(g_base + rva))(); }
static inline uint64_t Call1(uintptr_t rva, uint64_t a) { return ((uint64_t(*)(uint64_t))(g_base + rva))(a); }
static inline uint64_t Call2(uintptr_t rva, uint64_t a, uint64_t b) { return ((uint64_t(*)(uint64_t,uint64_t))(g_base + rva))(a,b); }
static inline int GetValue(int slot) { return slot == 1 ? g_part.load(std::memory_order_relaxed) : 0; }
static inline bool IsEnabled(int slot) { return slot == 1 && g_part.load(std::memory_order_relaxed) > 0; }

static void init_ctx_constants() {
    memset(g_ctx, 0, sizeof(g_ctx));
    ctv<int>(4) = 1; ctv<int>(8) = 0; ctv<int>(12) = 1; ctv<int>(16) = 0; ctv<int>(20) = 1;
    // wb_ctx.bin 的字段偏移表（7680..7772）。缺这些值会让 81F70 走无 hitbox 的兜底分支，
    // 也会让 CD40 的 yaw/pitch 写回块因偏移为 0 而整段跳过。
    static const int off[24] = {136,208,416,400,518,416,24,28,24,36,24,88,92,124,128,128,16,24,24,32,16,72,80,40};
    for (int i = 0; i < 24; ++i) ctv<int>(7680 + 4 * i) = off[i];
    // 0x1f98 是 WB 运行时缓存的全局命名空间 HitablePoint 托管 System.Type；首次 Target81F70 需要时解析并缓存，
    // 它同时是 R_4BB4208 的第二个参数，不能拿 1 当占位。
    ctv<uint64_t>(0x1f98) = 0;
    static const int w[5] = {23, 23, 23, 22, 9};
    for (int i = 0; i < 5; ++i) ctv<int>(C_W + 4 * i) = w[i];
    ctv<float>(C_ADJ) = 0.11f;
    static const float f[11] = {0.84f,0.84f,0.58f,0.34f,0.08f,0.42f,0.42f,0.64f,0.88f,1.18f,0.992f};
    for (int i = 0; i < 11; ++i) ctv<float>(C_FRAC + 4 * i) = f[i];
    g_depth = 0; g_depth2 = 0; g_miss = 0;
    g_normValid = false; g_normDir = {0.0f, 0.0f, 1.0f};
}

// 解析全局命名空间 HitablePoint 的托管 System.Type；WB 原 ctx+8088 就是这个对象。
static uint64_t ResolveHitablePointType() {
    void* h = dlopen("libil2cpp.so", RTLD_NOLOAD | RTLD_NOW);
    auto sym = [h](const char* n) -> void* {
        void* p = h ? dlsym(h, n) : nullptr;
        if (!p) p = dlsym(RTLD_DEFAULT, n);
        return p;
    };
    typedef void* (*DomainGetFn)();
    typedef void** (*DomainGetAssembliesFn)(void*, size_t*);
    typedef void* (*AssemblyGetImageFn)(void*);
    typedef const char* (*ImageGetNameFn)(void*);
    typedef void* (*ClassFromNameFn)(void*, const char*, const char*);
    typedef void* (*ClassGetTypeFn)(void*);
    typedef void* (*TypeGetObjectFn)(const void*);
    auto domain_get = (DomainGetFn)sym("il2cpp_domain_get");
    auto assemblies_get = (DomainGetAssembliesFn)sym("il2cpp_domain_get_assemblies");
    auto assembly_get_image = (AssemblyGetImageFn)sym("il2cpp_assembly_get_image");
    auto image_get_name = (ImageGetNameFn)sym("il2cpp_image_get_name");
    auto class_from_name = (ClassFromNameFn)sym("il2cpp_class_from_name");
    auto class_get_type = (ClassGetTypeFn)sym("il2cpp_class_get_type");
    auto type_get_object = (TypeGetObjectFn)sym("il2cpp_type_get_object");
    if (!domain_get || !assemblies_get || !assembly_get_image || !image_get_name || !class_from_name || !class_get_type || !type_get_object) {
        return 0;
    }
    void* domain = domain_get();
    if (!domain) return 0;
    size_t n = 0;
    void** asms = assemblies_get(domain, &n);
    // WB bb20 语义：按枚举顺序取首个 imageName 精确等于 wanted，
    // 或以 wanted+'.' 开头的 image；首匹配失败不扫描后续同名候选。
    const char* wanted = "Assembly-CSharp";
    const size_t wantedLen = strlen(wanted);
    void* targetImage = nullptr;
    for (size_t i = 0; i < n; ++i) {
        void* image = assembly_get_image(asms[i]);
        if (!image) continue;
        const char* iname = image_get_name(image);
        if (!iname) continue;
        bool exact = strcmp(iname, wanted) == 0;
        bool dottedPrefix = strncmp(iname, wanted, wantedLen) == 0 && iname[wantedLen] == '.';
        if (exact || dottedPrefix) { targetImage = image; break; }
    }
    if (!targetImage) {
        return 0;
    }
    const char* iname = image_get_name(targetImage);
    void* klass = class_from_name(targetImage, "", "HitablePoint");
    if (!klass) {
        return 0;
    }
    void* type = class_get_type(klass);
    if (!type) {
        return 0;
    }
    void* object = type_get_object(type);
    if (!object) {
        return 0;
    }
    return (uint64_t)(uintptr_t)object;
}

// ---- sub_40002AF81600：随机部位（权重/PRNG 与抓取一致） ----
static int RandomPart81600() {
    uint64_t v1 = ctv<uint64_t>(C_PRNG);
    if (!v1) {
        uint64_t now = NowNs();
        v1 = now ^ ((uint64_t)(uintptr_t)g_ctx >> 4) ^ ((uint64_t)(int)getpid() << 17) ^ 0xD1B54A32D192ED03ULL;
        if (!v1) v1 = 0x9E3779B97F4A7C15ULL;
    }
    uint64_t v5 = v1 - 0x61C8864680B583EBULL;
    ctv<uint64_t>(C_PRNG) = v5;
    int v6 = ctv<int>(C_W + 0) & ~(ctv<int>(C_W + 0) >> 31);
    int v7 = ctv<int>(C_W + 4) & ~(ctv<int>(C_W + 4) >> 31);
    int v8 = ctv<int>(C_W + 12) & ~(ctv<int>(C_W + 12) >> 31);
    int v9 = ctv<int>(C_W + 8) & ~(ctv<int>(C_W + 8) >> 31);
    int v11 = ctv<int>(C_W + 16) & ~(ctv<int>(C_W + 16) >> 31);
    uint32_t sum = (uint32_t)(v11 + v8 + v9 + v7 + v6);
    if (!sum) { sum = 100; v9 = 23; v8 = 22; v11 = 9; v7 = 23; v6 = 23; }
    uint64_t t = 0xBF58476D1CE4E5B9ULL * (v5 ^ (v5 >> 30));
    uint64_t t2 = t ^ (t >> 27);
    uint64_t t3 = 0x94D049BB133111EBULL * t2;
    uint32_t r = (uint32_t)(((t3 >> 63) ^ (t3 >> 32)) % sum);
    if ((uint32_t)v6 > r) return 1;
    uint32_t a = (uint32_t)v7 + (uint32_t)v6; if (a > r) return 2;
    uint32_t b = (uint32_t)v9 + a; if (b > r) return 3;
    uint32_t c = (uint32_t)v8 + b; if (c > r) return 4;
    if ((uint32_t)v11 + c <= r) return 1;
    return 5;
}

// ---- sub_40002AF81260：a2 是否属于本地玩家对象链 ----
static bool IsLocal81260(uint64_t a2) {
    if (!is_ptr(a2)) return false;
    uint64_t v5 = Call1(R_241D93C, 0); if (!is_ptr(v5)) return false;
    uint64_t v9 = 0; if (!rdv(v5 + OFF_OBJ, v9) || !is_ptr(v9)) return false;
    uint64_t v13 = 0; if (!rdv(v9 + OFF_B, v13) || !is_ptr(v13) || !v13) return false;
    uint64_t v17 = 0; if (!rdv(a2 + OFF_28, v17) || !is_ptr(v17)) return false;
    uint64_t v21 = 0; if (!rdv(v17 + OFF_50, v21)) return false;
    return v21 == v13;
}

// ---- sub_40002AF81B50（a4 非空时按原函数写出 12 字节坐标） ----
static bool Sub81B50(uint64_t* outObj, int32_t* outInt, void* a4) {
    if (!g_base) return false;
    uint64_t v9 = Call1(R_241D93C, 0); if (!is_ptr(v9)) return false;
    uint64_t v13 = 0; if (!rdv(v9 + OFF_OBJ, v13) || !is_ptr(v13)) return false;
    uint64_t v17 = 0; if (!rdv(v13 + OFF_B, v17) || !is_ptr(v17) || !v17) return false;
    if ((Call2(R_1812A20, v17, 0) & 1) == 0) return false;
    uint64_t v18 = Call2(R_17E8848, v17, 0); if (!is_ptr(v18)) return false;
    int32_t v33 = 0; if (!rdv(v18 + OFF_18, v33)) return false;
    if (a4 && (Call2(R_17E836C, v17, 0) & 1) != 0) {
        uint64_t v23 = Call2(R_17E8FB0, v17, 0);
        if (is_ptr(v23)) rd(v23 + OFF_18, a4, 12);
    }
    if (outObj) *outObj = v17;
    if (outInt) *outInt = v33;
    return true;
}


// ---- sub_40002AF86840：目标有效性判定（84A50/83560 依赖） ----
static bool Sub86840(uint64_t a2) {
    if (!g_base) return false;
    uint64_t v17 = 0; int32_t v16 = 0;
    bool v5 = Sub81B50(&v17, &v16, nullptr);
    if (v17 == a2 || !v5) return false;
    if ((Call2(R_1812A20, a2, 0) & 1) == 0) return false;
    uint64_t v6 = Call2(R_17E8848, a2, 0);
    if (!is_ptr(v6)) return false;
    int32_t v15 = v16;
    int32_t tmp = v16;
    if (rdv(v6 + 0x18, tmp)) v15 = tmp;
    if (v15 == v16) return false;
    uint64_t v11 = Call2(R_17E9C90, a2, 0);
    uint64_t v14 = Call2(R_182527C, a2, 0);
    return (((v11 | v14) ^ 1ULL) & 1ULL) != 0;
}

// ---- sub_40002AF81F70：命中盒选点（逐行对照 decomp 5888-6955） ----
struct Cand { float x, y, z, d2, dist, cs; };
static int Target81F70(uint64_t ctx, int part, void* out, int maxOut,
                       float a5, float a6, float a7, float a8, float a9, float a10) {
    (void)ctx;
    if (!g_base || !out) return 0;
    if (!ctv<int>(20)) return 0;
    if (ctv<uint64_t>(0x1f98) == 0) {
        uint64_t t = ResolveHitablePointType();
        if (t) ctv<uint64_t>(0x1f98) = t;
    }
    uint64_t domain = Call0(R_155F634);
    if (domain != 0) (void)Call1(R_155FA88, domain);
    uint64_t v23 = Call1(R_241D93C, 0); if (!is_ptr(v23)) return 0;
    uint64_t v167 = 0; if (!rdv(v23 + OFF_A, v167) || !is_ptr(v167)) return 0;
    uint64_t v170 = 0; int32_t v169 = 0;
    Vec3 origin{a5, a6, a7};
    if (!Sub81B50(&v170, &v169, &origin)) return 0;
    uint64_t v166 = 0; if (!rdv(v167 + 0x10, v166) || !is_ptr(v166)) return 0;
    int32_t v165 = 0; if (!rdv(v167 + OFF_18, v165)) return 0;
    if (v165 < 1 || v165 > 64) return 0;
    uint32_t v164 = 0; if (!rdv(v166 + OFF_18, v164)) return 0;
    int count = ((uint32_t)v165 < v164) ? v165 : (int)v164;
    if (count < 1) return 0;
    float inv = sqrtf(a8*a8 + a9*a9 + a10*a10);
    float nx=0,ny=0,nz=1; if (inv >= 0.00001f) { nx=a8/inv; ny=a9/inv; nz=a10/inv; }
    int idx = part >= 5 ? 1 : part; if (idx < 1 || idx > 4) return 0;
    float frac = ctv<float>(C_FRAC + 4*idx); if (frac <= 0.01f) frac = 0.84f;
    float adj = ctv<float>(C_ADJ); if (adj > 0.5f || adj < 0.0f) adj = 0.11f;
    float drop = ctv<float>(C_FRAC + 20 + 4*idx); if (drop <= 0.05f) drop = 0.42f;
    static const float heightTable[5] = {0.0f, 1.12f, 0.88f, 0.66f, 0.36f};
    Cand cand[16]; int nc = 0;
    for (int i = 0; i < count && nc < maxOut && nc < 16; ++i) {
        uint64_t v163 = 0; if (!rdv(v166 + 0x20 + 8ULL*i, v163) || !is_ptr(v163)) continue;
        uint64_t v162 = 0; if (!rdv(v163 + OFF_B, v162) || !is_ptr(v162) || v162 == v170) continue;
        bool v157 = (Call2(R_17E9C90, v162, 0) & 1) != 0;
        bool v154 = (Call2(R_182527C, v162, 0) & 1) != 0;
        uint64_t v72 = 0;
        if ((Call2(R_1812A20, v162, 0) & 1) != 0) { uint64_t t = Call2(R_17E8848, v162, 0); if (is_ptr(t)) v72 = t; }
        if (!is_ptr(v72)) continue;
        int32_t v160 = v169; if (!rdv(v72 + OFF_18, v160)) v160 = v169;
        if (v154 || v157 || v160 == v169) continue;

        int v148 = 0; bool hasNormal = false, hasSpecial = false;
        float specialBY = 0.0f, lo = 1.0e30f, hi = -1.0e30f;
        Vec3 centers[16], exts[16], specialA{};
        if (ctv<uint64_t>(0x1f98) != 0) {
            uint64_t v158 = ((uint64_t(*)(uint64_t,uint64_t,uint64_t))(g_base + R_4BB4208))(v163, ctv<uint64_t>(0x1f98), 0);
            if (is_ptr(v158)) {
                int32_t nbox = 0;
                if (rdv(v158 + OFF_18, nbox) && nbox > 0 && nbox <= 32) {
                    for (int j = 0; j < nbox; ++j) {
                        uint64_t v179 = 0; if (!rdv(v158 + 0x20 + 8ULL*j, v179) || !is_ptr(v179)) continue;
                        if ((Call2(R_16D683C, v179, 0) & 1) == 0) continue;
                        uint8_t flag = 0; rd(v179 + OFF_B, &flag, 1);
                        alignas(16) float A[4] = {0,0,0,0}, B[4] = {0,0,0,0};
                        ((void(*)(uint64_t,void*,void*,uint64_t))(g_base + R_16D68C4))(v179, A, B, 0);
                        if (!std::isfinite(A[0]) || !std::isfinite(A[1]) || !std::isfinite(A[2]) ||
                            !std::isfinite(B[0]) || !std::isfinite(B[1]) || !std::isfinite(B[2])) continue;
                        if (flag) {
                            if (!hasSpecial) { hasSpecial = true; specialBY = B[1]; specialA = {A[0],A[1],A[2]}; }
                            if (part == 5) break;
                        } else if (v148 <= 15) {
                            centers[v148] = {A[0],A[1],A[2]}; exts[v148] = {B[0],B[1],B[2]};
                            float hy = fabsf(B[1]); float l = A[1] - hy * 0.72f; float h = A[1] + hy * 0.72f;
                            if (l < lo) lo = l; if (h > hi) hi = h; ++v148; hasNormal = true;
                        }
                    }
                }
            }
        }
        Vec3 target{}; bool have = false;
        if (part == 5) {
            if (hasSpecial) { target = specialA; have = true; }
            else {
                if ((Call2(R_17E836C, v162, 0) & 1) == 0) goto NEXT_OBJ;
                uint64_t r = Call2(R_17E8FB0, v162, 0); if (!is_ptr(r)) goto NEXT_OBJ;
                Vec3 base{}; if (!rd(r + OFF_18, &base, 12)) goto NEXT_OBJ;
                target = {base.x, base.y + 1.45f, base.z};
                if (!std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(target.z)) goto NEXT_OBJ;
                have = true;
            }
        } else if (hasNormal) {
            if (hasSpecial) {
                float cap = (specialA.y - fabsf(specialBY)) - adj;
                if (hi > cap) hi = cap;
                if (lo > hi - 0.06f) lo = hi - 0.06f;
            }
            float want = lo + frac * fmaxf(hi - lo, 0.02f);
            int best = 0; if (v148 > 0) {
                float bd = 1.0e30f;
                for (int k = 0; k < v148; ++k) { float d = fabsf(centers[k].y - want); if (d < bd) { bd = d; best = k; } }
            }
            float cy = centers[best].y, hy = fabsf(exts[best].y);
            float high = (cy + hy) - 0.04f;
            if (hasSpecial) { float cap = (specialA.y - fabsf(specialBY)) - adj; if (high > cap) high = cap; }
            float low = (cy - hy) + 0.04f;
            if (low <= high) { if (want < low) want = low; if (want > high) want = high; }
            target = {centers[best].x, want, centers[best].z}; have = true;
        } else if (hasSpecial) {
            target = {specialA.x, specialA.y - drop, specialA.z}; have = true;
        } else {
            if ((Call2(R_17E836C, v162, 0) & 1) == 0) goto NEXT_OBJ;
            uint64_t r = Call2(R_17E8FB0, v162, 0); if (!is_ptr(r)) goto NEXT_OBJ;
            Vec3 base{}; if (!rd(r + OFF_18, &base, 12)) goto NEXT_OBJ;
            target = {base.x, base.y + heightTable[idx], base.z};
            if (!std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(target.z)) goto NEXT_OBJ;
            have = true;
        }
        if (have) {
            float dx = target.x - a5, dy = target.y - a6, dz = target.z - a7;
            float d2 = dx*dx + dy*dy + dz*dz; float dist = sqrtf(d2); float cs = 1.0f;
            if (dist > 0.0001f) cs = ((nx*dx + ny*dy + nz*dz) * (1.0f / dist));
            cand[nc++] = {target.x, target.y, target.z, d2, dist, cs};
        }
NEXT_OBJ: ;
    }
    if (nc < 1) { ++g_miss; return 0; }
    for (int i = 0; i < nc - 1; ++i) {
        for (int j = i + 1; j < nc; ++j) {
            float diff = cand[j].cs - cand[i].cs;
            if (diff > 0.002f || (fabsf(diff) <= 0.002f && cand[j].d2 < cand[i].d2)) { Cand t = cand[i]; cand[i] = cand[j]; cand[j] = t; }
        }
    }
    memcpy(out, cand, (size_t)nc * sizeof(Cand));
    return nc;
}

// ---- sub_40002AF853E0：方向向量→四元数（返回 4 floats） ----
static Vec4 Quat853E0(float a1, float a2, float a3) {
    float x, y, z;
    float len = sqrtf(a1*a1 + a2*a2 + a3*a3);
    if (len >= 0.00001f) { x = a1 / len; y = a2 / len; z = a3 / len; }
    else { x = 0.0f; y = 0.0f; z = 1.0f; }
    float s0, s2;
    if (fabsf(y) > 0.999f) { s0 = 0.0f; s2 = (y > 0.0f) ? -1.0f : 1.0f; }
    else { s0 = 1.0f; s2 = 0.0f; }
    float s19 = z * s0 - y * s2;
    float s18 = x * s2;
    float s17 = -x * s0;
    float n = sqrtf(s19*s19 + s18*s18 + s17*s17);
    float A = 0.0f, B = 0.0f, C = 0.0f;
    if (n >= 0.00001f) { float inv = 1.0f / n; A = s19 * inv; B = s18 * inv; C = s17 * inv; }
    float t1 = z * B, t2 = z * A, t16 = y * A;
    float u18 = x * C, u17 = y * C;
    float u1 = t2 - u18;
    float u2 = u17 - t1;
    float u17b = A + u1;
    float u18b = x * B;
    float trace = z + u17b;
    float u16 = u18b - t16;
    if (trace > 0.0f) {
        float r = 2.0f * sqrtf(trace + 1.0f);
        return {(u16 - y) / r, (x - C) / r, (B - u2) / r, r * 0.25f};
    }
    if (A > z && A > u1) {
        float r = 2.0f * sqrtf((A + 1.0f) - u1 - z);
        return {r * 0.25f, (B + u2) / r, (x + C) / r, (u16 - y) / r};
    }
    if (u1 > z) {
        float r = 2.0f * sqrtf((u1 + 1.0f) - A - z);
        return {(B + u2) / r, r * 0.25f, (y + u16) / r, (x - C) / r};
    }
    float r = 2.0f * sqrtf((z + 1.0f) - A - u1);
    return {(x + C) / r, (y + u16) / r, r * 0.25f, (B - u2) / r};
}

// ---- sub_40002AF86A20：从游戏命中盒求四元数朝向 ----
static int Aim86A20(float* outQuat, Vec3* outPoint, float a4, float a5, float a6) {
    Vec3 local{};
    if (!Sub81B50(nullptr, nullptr, &local)) return 0;
    float dd = (a4-local.x)*(a4-local.x) + (a5-local.y)*(a5-local.y) + (a6-local.z)*(a6-local.z);
    if (!(dd <= 16.0f)) return 0;
    int part = 0;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) part = 5;
    else {
        part = GetValue(1);
        if (!IsEnabled(1)) return 0;
        if (ctv<int>(4) != 1) return 0;
        if ((unsigned)(part - 1) >= 4) {
            if (part != 5) return 0;
            int c = ctv<int>(C_PART_CACHE);
            if ((unsigned)(c - 1) < 5) part = c;
            else {
                c = RandomPart81600(); ctv<int>(C_PART_CACHE) = c; ctv<uint64_t>(C_PART_TIME) = NowNs();
                if (c < 1) return 0;
                part = c;
            }
        }
    }
    uint64_t now = NowNs();
    if (ctv<int>(C_AC_VALID)) {
        uint64_t t = ctv<uint64_t>(C_AC_TIME);
        if (now >= t && now - t <= 0x7270DFFULL) {
            Vec4 q = Quat853E0(ctv<float>(C_AC_X) - a4, ctv<float>(C_AC_Y) - a5, ctv<float>(C_AC_Z) - a6);
            memcpy(outQuat, &q, 16);
            if (outPoint) *outPoint = {ctv<float>(C_AC_X), ctv<float>(C_AC_Y), ctv<float>(C_AC_Z)};
            return 1;
        }
    }
    float dx, dy, dz;
    if (g_normValid) { dx = g_normDir.x; dy = g_normDir.y; dz = g_normDir.z; }
    else {
        float qx = outQuat[0], qy = outQuat[1], qz = outQuat[2], qw = outQuat[3];
        float v33 = 2.0f * (qx * qz + qy * qw);
        float v34 = 2.0f * (qy * qz - qx * qw);
        float v35 = 1.0f - 2.0f * (qx * qx + qy * qy);
        float n = sqrtf(v35*v35 + v33*v33 + v34*v34);
        if (n >= 0.00001f) { dx = v33 / n; dy = v34 / n; dz = v35 / n; }
        else { dx = 0.0f; dy = 0.0f; dz = 1.0f; }
    }
    if (ctv<int>(20)) {
        uint64_t now2 = NowNs();
        bool have = false; Vec3 target{};
        if (ctv<int>(C_CD_VALID) != 0 && ctv<int>(C_CD_PART) == part) {
            uint64_t t = ctv<uint64_t>(C_CD_TIME);
            if (now2 >= t && now2 - t <= 0x17D783FULL) {
                target = {ctv<float>(C_CD_X), ctv<float>(C_CD_Y), ctv<float>(C_CD_Z)}; have = true;
            }
        }
        if (!have) {
            Cand c[16];
            if (Target81F70(0, part, c, 16, a4, a5, a6, dx, dy, dz) >= 1) {
                target = {c[0].x, c[0].y, c[0].z}; have = true;
            }
        }
        if (have) {
            Vec4 q = Quat853E0(target.x - a4, target.y - a5, target.z - a6);
            memcpy(outQuat, &q, 16);
            if (outPoint) *outPoint = target;
            return 1;
        }
    }
    return 0;
}

// ---- site 0x177c124 ← sub_40002AF7BF90：重入计数/方向缓存维护 ----
static uint64_t (*g_orig_7bf90)(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t) = nullptr;
static uint64_t Hook_7bf90(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6) {
    bool v17 = IsLocal81260(a1);
    if (g_depth != 0 || !v17) goto GATE;
    if (GetValue(1) == 5 && GetValue(2) <= 0 && IsEnabled(1) && ctv<int>(4) == 1) {
        ctv<int>(C_PART_CACHE) = RandomPart81600();
        ctv<uint64_t>(C_PART_TIME) = NowNs();
        ctv<int>(C_CD_VALID) = 0;
    }
GATE:
    if (!(GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1)) {
        int v20 = GetValue(1);
        bool gate = false;
        if (IsEnabled(1) && ctv<int>(4) == 1) {
            if ((unsigned)(v20 - 1) < 4) gate = true;
            else if (v20 == 5) {
                int v21 = ctv<int>(C_PART_CACHE);
                if ((unsigned)(v21 - 1) >= 5) {
                    v21 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v21; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
                gate = v21 > 0;
            }
        }
        if (!gate && !(GetValue(4) >= 1 && IsEnabled(4) && ctv<int>(16) == 1)) return g_orig_7bf90(a1,a2,a3,a4,a5,a6);
    }
    bool savedValid = g_normValid; Vec3 saved = g_normDir;
    if (v17) {
        ctv<int>(C_CD_VALID) = 0;
        ctv<int>(C_AIM_STATE) = 0;
        g_normValid = false;
        ++g_depth;
        g_orig_7bf90(a1,a2,a3,a4,a5,a6);
        g_normValid = savedValid;
        --g_depth;
        g_normDir = saved;
        return (uint64_t)(uintptr_t)&g_normDir;
    }
    return g_orig_7bf90(a1,a2,a3,a4,a5,a6);
}

// ---- site 0x170ad2c / 0x170f68c ← sub_40002AF81790：改写瞄准方向 ----
typedef Vec4 (*OrigVec4Fn)(uint64_t,uint64_t,uint64_t,uint64_t);
static OrigVec4Fn g_orig_81790a = nullptr;
static OrigVec4Fn g_orig_81790b = nullptr;
static Vec4 Apply81790(Vec4 orig) {
    int v21 = 0;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) v21 = 5;
    else {
        v21 = GetValue(1);
        if (!IsEnabled(1) || ctv<int>(4) != 1) return orig;
        if ((unsigned)(v21 - 1) >= 4) {
            if (v21 != 5) return orig;
            v21 = ctv<int>(C_PART_CACHE);
            if ((unsigned)(v21 - 1) >= 5) {
                v21 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v21; ctv<uint64_t>(C_PART_TIME) = NowNs();
            }
        }
    }
    if (v21 >= 1 && g_depth >= 1) {
        if (!g_normValid) {
            float len = sqrtf(orig.x*orig.x + orig.y*orig.y + orig.z*orig.z);
            if (len >= 0.00001f) g_normDir = {orig.x/len, orig.y/len, orig.z/len};
            else g_normDir = {0.0f,0.0f,1.0f};
            g_normValid = true;
        }
        Vec3 origin{}; uint64_t obj = 0; int32_t tag = 0;
        if (Sub81B50(&obj, &tag, &origin)) {
            float oy = origin.y + 1.35f;
            Vec3 target{}; bool have = false;
            if (ctv<int>(20)) {
                uint64_t now = NowNs();
                if (ctv<int>(C_CD_VALID) != 0 && ctv<int>(C_CD_PART) == v21) {
                    uint64_t t = ctv<uint64_t>(C_CD_TIME);
                    if (now >= t && now - t <= 0x17D783FULL) {
                        target = {ctv<float>(C_CD_X), ctv<float>(C_CD_Y), ctv<float>(C_CD_Z)}; have = true;
                    }
                }
                if (!have) {
                    Cand c[16];
                    if (Target81F70(0, v21, c, 16, origin.x, oy, origin.z, g_normDir.x, g_normDir.y, g_normDir.z) >= 1) {
                        target = {c[0].x, c[0].y, c[0].z}; have = true;
                    }
                }
            }
            if (!have) return orig;
            float dx = target.x - origin.x, dy = target.y - oy, dz = target.z - origin.z;
            float len = sqrtf(dx*dx + dy*dy + dz*dz);
            if (len >= 0.00001f) { float inv = 1.0f / len; return {dx*inv, dy*inv, dz*inv, 0}; }
            return {0, 0, 1, 0};
        }
    }
    return orig;
}
static Vec4 Hook_81790a(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4) {
    Vec4 orig = g_orig_81790a(a1,a2,a3,a4); return Apply81790(orig);
}
static Vec4 Hook_81790b(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4) {
    Vec4 orig = g_orig_81790b(a1,a2,a3,a4); return Apply81790(orig);
}

// ---- site 0x19e73dc ← sub_40002AF7C820：满足门控时直接返回传入向量 ----
typedef Vec4 (*OrigC820)(uint64_t,uint64_t,Vec4);
static OrigC820 g_orig_c820 = nullptr;
static Vec4 Hook_c820(uint64_t a1,uint64_t a2,Vec4 rot) {
    if (g_depth >= 1) {
        bool active = false;
        if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) active = true;
        else {
            int p = GetValue(1);
            if (IsEnabled(1) && ctv<int>(4) == 1) {
                if ((unsigned)(p - 1) < 4) active = true;
                else if (p == 5) {
                    int c = ctv<int>(C_PART_CACHE);
                    if ((unsigned)(c - 1) >= 5) {
                        c = RandomPart81600(); ctv<int>(C_PART_CACHE) = c; ctv<uint64_t>(C_PART_TIME) = NowNs();
                    }
                    active = c > 0;
                }
            }
        }
        if (active) return rot;
    }
    return g_orig_c820(a1,a2,rot);
}

// ---- site 0x17eaf10 ← sub_40002AF7E9A0：用 86A20 改写传入的四元数 ----
typedef uint64_t (*OrigE9A0)(uint64_t,uint64_t,uint64_t,uint64_t,f4,f4,f4,float,float,float,float,Vec3);
static OrigE9A0 g_orig_e9a0 = nullptr;
static uint64_t Hook_e9a0(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,f4 a5,f4 a6,f4 a7,float a8,float a9,float a10,float a11,Vec3 localPos) {
    float q[4] = {a8, a9, a10, a11};
    Aim86A20(q, nullptr, a5[0], a6[0], a7[0]);
    f4 nq = {q[0], q[1], q[2], q[3]};
    return g_orig_e9a0(a1,a2,a3,a4,a5,a6,a7,nq[0],nq[1],nq[2],nq[3],localPos);
}

// ---- site 0x17eb42c ← sub_40002AF7E6C0 / 0x17ebcec ← sub_40002AF7EE40 ----
typedef uint64_t (*OrigE6C0)(uint64_t,uint64_t,uint64_t,uint64_t,f4,f4,f4,float,float,float,float,Vec3);
static OrigE6C0 g_orig_e6c0 = nullptr;
static OrigE6C0 g_orig_ee40 = nullptr;
static uint64_t E6C0_body(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,f4 a5,f4 a6,f4 a7,float a8,float a9,float a10,float a11,Vec3 localPos, OrigE6C0 orig) {
    float v28=a8, v29=a9, v30=a10, v31=a11;
    int v19;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) v19 = 5;
    else {
        v19 = GetValue(1);
        if (!IsEnabled(1) || ctv<int>(4) != 1) v19 = 0;
        else if ((unsigned)(v19 - 1) >= 4) {
            if (v19 != 5) v19 = 0;
            else {
                v19 = ctv<int>(C_PART_CACHE);
                if ((unsigned)(v19 - 1) >= 5) {
                    v19 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v19; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
            }
        }
    }
    bool v20 = (GetValue(4) >= 1 && IsEnabled(4)) ? (ctv<int>(16) == 1) : false;
    int v25 = 0;
    if (v19 > 0 || v20) {
        Vec3 base{};
        if (Sub81B50(nullptr, nullptr, &base)) {
            float dx=a5[0]-base.x, dy=a6[0]-base.y, dz=a7[0]-base.z;
            if (dx*dx + dy*dy + dz*dz <= 16.0f) {
                Aim86A20(&v28, nullptr, a5[0], a6[0], a7[0]);
                ++g_depth2; v25 = 1;
            }
        }
    }
    uint64_t r = orig(a1,a2,a3,a4,a5,a6,a7,v28,v29,v30,v31,localPos);
    if (v25) --g_depth2;
    return r;
}
static uint64_t Hook_e6c0(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,f4 a5,f4 a6,f4 a7,float a8,float a9,float a10,float a11,Vec3 localPos) {
    return E6C0_body(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,localPos,g_orig_e6c0);
}
static uint64_t Hook_ee40(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,f4 a5,f4 a6,f4 a7,float a8,float a9,float a10,float a11,Vec3 localPos) {
    return E6C0_body(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,localPos,g_orig_ee40);
}

// ---- site 0x17eb8a4 ← sub_40002AF7EAF0 ----
typedef uint64_t (*OrigEAF0)(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,f4,f4,float,float,float,float,float,Vec3,Vec3);
static OrigEAF0 g_orig_eaf0 = nullptr;
static uint64_t Hook_eaf0(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5,f4 a6,f4 a7,float a8,float a9,float a10,float a11,float a12,Vec3 localPos,Vec3 hitPos) {
    float v45 = a8, v39 = a9, v40 = a10, v41 = a11, v42 = a12;
    int v20;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) v20 = 5;
    else {
        v20 = GetValue(1);
        if (!IsEnabled(1) || ctv<int>(4) != 1) v20 = 0;
        else if ((unsigned)(v20 - 1) >= 4) {
            if (v20 != 5) v20 = 0;
            else {
                v20 = ctv<int>(C_PART_CACHE);
                if ((unsigned)(v20 - 1) >= 5) {
                    v20 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v20; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
            }
        }
    }
    bool v21 = (GetValue(4) >= 1 && IsEnabled(4)) ? (ctv<int>(16) == 1) : false;
    if (v20 > 0 || v21) {
        Vec3 base{};
        if (Sub81B50(nullptr, nullptr, &base)) {
            float dx=a6[0]-base.x, dy=a7[0]-base.y, dz=v45-base.z;
            if (dx*dx + dy*dy + dz*dz <= 16.0f) {
                uint64_t now = NowNs();
                if (ctv<int>(C_AC_VALID) && now >= ctv<uint64_t>(C_AC_TIME) && now - ctv<uint64_t>(C_AC_TIME) <= 0x7270DFFULL) {
                    Vec4 q = Quat853E0(ctv<float>(C_AC_X) - a6[0], ctv<float>(C_AC_Y) - a7[0], ctv<float>(C_AC_Z) - v45);
                    v39 = q.x; v40 = q.y; v41 = q.z; v42 = q.w;
                } else if (v20 >= 1) {
                    Vec3 dummy{};
                    Aim86A20(&v39, &dummy, a6[0], a7[0], v45);
                }
            }
        }
    }
    return g_orig_eaf0(a1,a2,a3,a4,a5,a6,a7,v45,v39,v40,v41,v42,localPos,hitPos);
}


// ---- site 0x19e90cc ← sub_40002AF7D6E0 ----
typedef uint64_t (*OrigD6E0)(uint64_t,uint64_t,uint64_t,uint64_t,uint32_t,uint64_t,f4,f4,f4,f4,f4,f4,f4);
static OrigD6E0 g_orig_d6e0 = nullptr;
static uint64_t Hook_d6e0(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint32_t a5,uint64_t a6,
                          f4 a7,f4 a8,f4 a9,f4 a10,f4 a11,f4 a12,f4 a13) {
    int part = 0;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) part = 5;
    else {
        part = GetValue(1);
        if (!IsEnabled(1) || ctv<int>(4) != 1) return g_orig_d6e0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13);
        if ((unsigned)(part - 1) >= 4) {
            if (part != 5) return g_orig_d6e0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13);
            part = ctv<int>(C_PART_CACHE);
            if ((unsigned)(part - 1) >= 5) {
                part = RandomPart81600(); ctv<int>(C_PART_CACHE) = part; ctv<uint64_t>(C_PART_TIME) = NowNs();
                if (part < 1) return g_orig_d6e0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13);
            }
        }
    }
    uint64_t v58 = 0;
    if (Sub81B50(&v58, nullptr, nullptr) && v58 == a2) {
        float dx, dy, dz;
        if (g_normValid) { dx = g_normDir.x; dy = g_normDir.y; dz = g_normDir.z; }
        else {
            float qx = a10[0], qy = a11[0], qz = a12[0], qw = a13[0];
            float v37 = 2.0f * (qx * qz + qw * qy);
            float v38 = 2.0f * (qy * qz - qw * qx);
            float v39 = 1.0f - 2.0f * (qx * qx + qy * qy);
            float n = sqrtf(v39 * v39 + v37 * v37 + v38 * v38);
            dx = 0.0f; dy = 0.0f; dz = 1.0f;
            if (n >= 0.00001f) { float inv = 1.0f / n; dx = v37 * inv; dy = v38 * inv; dz = v39 * inv; }
        }
        if (ctv<int>(20)) {
            uint64_t now = NowNs();
            bool have = false; float tx = 0, ty = 0, tz = 0;
            if (ctv<int>(C_CD_VALID) != 0 && ctv<int>(C_CD_PART) == part) {
                uint64_t t = ctv<uint64_t>(C_CD_TIME);
                if (now >= t && now - t <= 0x17D783FULL) {
                    tx = ctv<float>(C_CD_X); ty = ctv<float>(C_CD_Y); tz = ctv<float>(C_CD_Z); have = true;
                }
            }
            if (!have) {
                Cand c[16];
                if (Target81F70(0, part, c, 16, a7[0], a8[0], a9[0], dx, dy, dz) >= 1) {
                    tx = c[0].x; ty = c[0].y; tz = c[0].z; have = true;
                }
            }
            if (have) {
                Vec4 q = Quat853E0(tx - a7[0], ty - a8[0], tz - a9[0]);
                a10[0] = q.x; a11[0] = q.y; a12[0] = q.z; a13[0] = q.w;
            }
        }
    }
    return g_orig_d6e0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13);
}

// ---- site 0x1954f0c ← sub_40002AF7DAA0 ----
typedef uint64_t (*OrigDAA0)(uint64_t,uint64_t,uint32_t,uint64_t,uint64_t,f4,f4,f4,f4,f4,f4,f4,f4);
static OrigDAA0 g_orig_daa0 = nullptr;
static uint64_t Hook_daa0(uint64_t a1,uint64_t a2,uint32_t a3,uint64_t a4,uint64_t a5,
                          f4 a6,f4 a7,f4 a8,f4 a9,f4 a10,f4 a11,f4 a12,f4 a13) {
    if (GetValue(1) > 0 || GetValue(2) >= 1) {
        uint64_t v70 = 0;
        bool v32 = Sub81B50(&v70, nullptr, nullptr) && (v70 == a2);
        if (v32 && g_depth == 0) {
            uint64_t now = NowNs();
            uint64_t t = ctv<uint64_t>(C_PART_TIME);
            if (now >= t && now - t >= 0x2160EC1ULL && GetValue(1) == 5 && GetValue(2) <= 0 && IsEnabled(1) && ctv<int>(4) == 1) {
                ctv<int>(C_PART_CACHE) = RandomPart81600();
                ctv<uint64_t>(C_PART_TIME) = NowNs();
                ctv<int>(C_CD_VALID) = 0;
            }
        }
        int v40 = 0; bool ok = false;
        if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) { v40 = 5; ok = true; }
        else {
            v40 = GetValue(1);
            if (IsEnabled(1) && ctv<int>(4) == 1) {
                if ((unsigned)(v40 - 1) < 4) ok = true;
                else if (v40 == 5) {
                    v40 = ctv<int>(C_PART_CACHE);
                    if ((unsigned)(v40 - 1) >= 5) {
                        v40 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v40; ctv<uint64_t>(C_PART_TIME) = NowNs();
                    }
                    ok = v40 >= 1;
                }
            }
        }
        if (ok && v32) {
            float dx, dy, dz;
            if (g_normValid) { dx = g_normDir.x; dy = g_normDir.y; dz = g_normDir.z; }
            else {
                float qx = a9[0], qy = a10[0], qz = a11[0], qw = a12[0];
                float v45 = 2.0f * (qx * qz + qw * qy);
                float v46 = 2.0f * (qy * qz - qw * qx);
                float v47 = 1.0f - 2.0f * (qx * qx + qy * qy);
                float n = sqrtf(v47 * v47 + v45 * v45 + v46 * v46);
                dx = 0.0f; dy = 0.0f; dz = 1.0f;
                if (n >= 0.00001f) { float inv = 1.0f / n; dx = v45 * inv; dy = v46 * inv; dz = v47 * inv; }
            }
            if (ctv<int>(20)) {
                uint64_t now = NowNs();
                bool have = false; float tx = 0, ty = 0, tz = 0;
                if (ctv<int>(C_CD_VALID) != 0 && ctv<int>(C_CD_PART) == v40) {
                    uint64_t t = ctv<uint64_t>(C_CD_TIME);
                    if (now >= t && now - t <= 0x17D783FULL) {
                        tx = ctv<float>(C_CD_X); ty = ctv<float>(C_CD_Y); tz = ctv<float>(C_CD_Z); have = true;
                    }
                }
                if (!have) {
                    Cand c[16];
                    if (Target81F70(0, v40, c, 16, a6[0], a7[0], a8[0], dx, dy, dz) >= 1) {
                        tx = c[0].x; ty = c[0].y; tz = c[0].z; have = true;
                        ctv<int>(C_CD_PART) = v40;
                        ctv<uint64_t>(C_CD_TIME) = now;
                        ctv<float>(C_CD_X) = tx; ctv<float>(C_CD_Y) = ty; ctv<float>(C_CD_Z) = tz;
                        ctv<int>(C_CD_VALID) = 1;
                    }
                }
                if (have) {
                    Vec4 q = Quat853E0(tx - a6[0], ty - a7[0], tz - a8[0]);
                    a9[0] = q.x; a10[0] = q.y; a11[0] = q.z; a12[0] = q.w;
                    return g_orig_daa0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13);
                }
            }
        }
    }
    return g_orig_daa0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13);
}

// ---- site 0x177e730 ← sub_40002AF7C2E0 ----
typedef uint64_t (*OrigC2E0)(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);
static OrigC2E0 g_orig_c2e0 = nullptr;
static uint64_t Hook_c2e0(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5,uint64_t a6,uint64_t a7,uint64_t a8,uint64_t a9,uint64_t a10,uint64_t a11,uint64_t a12,uint64_t a13) {
    bool v19 = IsLocal81260(a1);
    if (g_depth != 0 || !v19) goto GATE;
    if (GetValue(1) == 5 && GetValue(2) <= 0 && IsEnabled(1) && ctv<int>(4) == 1) {
        ctv<int>(C_PART_CACHE) = RandomPart81600();
        ctv<uint64_t>(C_PART_TIME) = NowNs();
        ctv<int>(C_CD_VALID) = 0;
    }
GATE:
    if (!(GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1)) {
        int v22 = GetValue(1);
        bool gate = false;
        if (IsEnabled(1) && ctv<int>(4) == 1) {
            if ((unsigned)(v22 - 1) < 4) gate = true;
            else if (v22 == 5) {
                int v23 = ctv<int>(C_PART_CACHE);
                if ((unsigned)(v23 - 1) >= 5) {
                    v23 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v23; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
                gate = v23 > 0;
            }
        }
        if (!gate && !(GetValue(4) >= 1 && IsEnabled(4) && ctv<int>(16) == 1))
            return g_orig_c2e0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10 & 1,a11,a12,a13);
    }
    bool savedValid = g_normValid; Vec3 saved = g_normDir;
    if (v19) {
        ctv<int>(C_CD_VALID) = 0;
        ctv<int>(C_AIM_STATE) = 0;
        g_normValid = false;
        ++g_depth;
        g_orig_c2e0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10 & 1,a11,a12,a13);
        g_normValid = savedValid;
        --g_depth;
        g_normDir = saved;
        return (uint64_t)(uintptr_t)&g_normDir;
    }
    return g_orig_c2e0(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10 & 1,a11,a12,a13);
}


// ---- 86DA0 family (sites 0x17eb5a4 / 0x17ecc28): full register capture ----
// 该 handler 用 x0 作为原函数指针，参数含 x1..x5、q0..q5、栈上 quat(16B)+float；
// 用 C 形参无法表达 x0=fn 与栈上 16B，这里用 naked 入口保存全部参数寄存器。
struct alignas(16) RegFrame86 {
    uint64_t x[9];      // 0..71
    uint64_t pad;       // 72
    f4 q[8];            // 80..207
    uint64_t sp;        // 208
    uint64_t pad2;      // 216
    uint64_t x30;       // 224：naked 入口用 bl 调 dispatch，必须自己保存返回地址
};
static void* g_orig_86da0a = nullptr;
static void* g_orig_86da0b = nullptr;
extern "C" __attribute__((naked)) void Hlsd86EntryA() {
    __asm__ __volatile__(
        "sub sp, sp, #0x100\n"
        "stp x0, x1, [sp, #0]\n"
        "stp x2, x3, [sp, #16]\n"
        "stp x4, x5, [sp, #32]\n"
        "stp x6, x7, [sp, #48]\n"
        "str x8, [sp, #64]\n"
        "stp q0, q1, [sp, #80]\n"
        "stp q2, q3, [sp, #112]\n"
        "stp q4, q5, [sp, #144]\n"
        "stp q6, q7, [sp, #176]\n"
        "str x30, [sp, #224]\n"
        "add x9, sp, #0x100\n"
        "str x9, [sp, #208]\n"
        "mov x0, sp\n"
        "bl Hlsd86DispatchA\n"
        "ldr x30, [sp, #224]\n"
        "add sp, sp, #0x100\n"
        "ret\n"
    );
}
extern "C" __attribute__((naked)) void Hlsd86EntryB() {
    __asm__ __volatile__(
        "sub sp, sp, #0x100\n"
        "stp x0, x1, [sp, #0]\n"
        "stp x2, x3, [sp, #16]\n"
        "stp x4, x5, [sp, #32]\n"
        "stp x6, x7, [sp, #48]\n"
        "str x8, [sp, #64]\n"
        "stp q0, q1, [sp, #80]\n"
        "stp q2, q3, [sp, #112]\n"
        "stp q4, q5, [sp, #144]\n"
        "stp q6, q7, [sp, #176]\n"
        "str x30, [sp, #224]\n"
        "add x9, sp, #0x100\n"
        "str x9, [sp, #208]\n"
        "mov x0, sp\n"
        "bl Hlsd86DispatchB\n"
        "ldr x30, [sp, #224]\n"
        "add sp, sp, #0x100\n"
        "ret\n"
    );
}
extern "C" __attribute__((naked)) uint64_t HlsdCallFrame86(uint64_t fn, RegFrame86* f) {
    __asm__ __volatile__(
        "sub sp, sp, #32\n"
        "stp x19, x20, [sp, #0]\n"
        "str x30, [sp, #16]\n"
        "mov x19, x1\n"
        "mov x20, sp\n"
        "mov x16, x0\n"
        "ldr x0, [x19, #0]\n"
        "ldr x1, [x19, #8]\n"
        "ldr w2, [x19, #16]\n"
        "ldr w3, [x19, #24]\n"
        "ldr x4, [x19, #32]\n"
        "ldr x5, [x19, #40]\n"
        "ldr x8, [x19, #64]\n"
        "ldp q0, q1, [x19, #80]\n"
        "ldp q2, q3, [x19, #112]\n"
        "ldp q4, q5, [x19, #144]\n"
        "ldr x9, [x19, #208]\n"
        "sub sp, sp, #0x40\n"
        "ldp x10, x11, [x9]\n"
        "stp x10, x11, [sp]\n"
        "ldp x10, x11, [x9, #16]\n"
        "stp x10, x11, [sp, #16]\n"
        "ldp x10, x11, [x9, #32]\n"
        "stp x10, x11, [sp, #32]\n"
        "ldp x10, x11, [x9, #48]\n"
        "stp x10, x11, [sp, #48]\n"
        "blr x16\n"
        "mov sp, x20\n"
        "ldr x30, [sp, #16]\n"
        "ldp x19, x20, [sp], #32\n"
        "ret\n"
    );
}
// 86DA0 的“直接返回原函数”路径：按入口寄存器原样恢复并调用 Dobby orig，
// 不经 HlsdCallFrame86 的参数/栈重组，保证 part=0 与 WB 的早退路径一致。
extern "C" __attribute__((naked)) uint64_t HlsdCallRaw86(uint64_t fn, RegFrame86* f) {
    __asm__ __volatile__(
        "stp x29, x30, [sp, #-0x20]!\n"
        "mov x29, sp\n"
        "str x19, [sp, #0x10]\n"
        "mov x16, x0\n"
        "mov x19, x1\n"
        "ldp x0, x1, [x19, #0]\n"
        "ldp x2, x3, [x19, #16]\n"
        "ldp x4, x5, [x19, #32]\n"
        "ldp x6, x7, [x19, #48]\n"
        "ldr x8, [x19, #64]\n"
        "ldp q0, q1, [x19, #80]\n"
        "ldp q2, q3, [x19, #112]\n"
        "ldp q4, q5, [x19, #144]\n"
        "ldp q6, q7, [x19, #176]\n"
        "ldr x9, [x19, #208]\n"
        "sub sp, sp, #0x40\n"
        "ldp x10, x11, [x9]\n"
        "stp x10, x11, [sp]\n"
        "ldp x10, x11, [x9, #16]\n"
        "stp x10, x11, [sp, #16]\n"
        "ldp x10, x11, [x9, #32]\n"
        "stp x10, x11, [sp, #32]\n"
        "ldp x10, x11, [x9, #48]\n"
        "stp x10, x11, [sp, #48]\n"
        "blr x16\n"
        "mov sp, x29\n"
        "ldr x19, [sp, #0x10]\n"
        "ldp x29, x30, [sp], #0x20\n"
        "ret\n"
    );
}
static uint64_t Hlsd86DispatchCommon(RegFrame86* f, uint64_t fn) {
    float ax = f->q[0][0], ay = f->q[1][0], az = f->q[2][0];
    float bx = f->q[3][0], by = f->q[4][0], bz = f->q[5][0];
    int part = 0;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) part = 5;
    else {
        part = GetValue(1);
        if (!IsEnabled(1) || ctv<int>(4) != 1) part = 0;
        else if ((unsigned)(part - 1) >= 4) {
            if (part != 5) part = 0;
            else {
                part = ctv<int>(C_PART_CACHE);
                if ((unsigned)(part - 1) >= 5) {
                    part = RandomPart81600(); ctv<int>(C_PART_CACHE) = part; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
            }
        }
    }
    bool v27 = (GetValue(4) >= 1 && IsEnabled(4)) ? (ctv<int>(16) == 1) : false;
    if (!((part >= 1 || v27) && g_depth == 0)) return HlsdCallRaw86(fn, f);
    bool near = false;
    Vec3 base{};
    if (Sub81B50(nullptr, nullptr, &base)) {
        float dx = ax - base.x, dy = ay - base.y, dz = az - base.z;
        if (dx*dx + dy*dy + dz*dz <= 16.0f) near = true;
    }
    if (!near) {
        if (Sub81B50(nullptr, nullptr, &base)) {
            float dx = bx - base.x, dy = by - base.y, dz = bz - base.z;
            if (dx*dx + dy*dy + dz*dz <= 16.0f) near = true;
        }
    }
    if (!near) return HlsdCallRaw86(fn, f);
    // 原 86DA0 在自己的栈帧里写回新四元数；这里先复制 64B 栈参，再改写副本，
    // 不污染调用方原始栈上的局部变量。
    alignas(16) uint8_t stackArgs[64];
    memcpy(stackArgs, reinterpret_cast<const void*>(static_cast<uintptr_t>(f->sp)), sizeof(stackArgs));
    if (part >= 1 && g_depth2 == 0) {
        float q[4];
        memcpy(q, stackArgs, 16);
        Aim86A20(q, nullptr, bx, by, bz);
        memcpy(stackArgs, q, 16);
    }
    RegFrame86 f2 = *f;
    f2.sp = (uint64_t)(uintptr_t)stackArgs;
    ++g_depth2;
    uint64_t r = HlsdCallFrame86(fn, &f2);
    --g_depth2;
    return r;
}
extern "C" uint64_t Hlsd86DispatchA(RegFrame86* f) {
    return Hlsd86DispatchCommon(f, (uint64_t)(uintptr_t)g_orig_86da0a);
}
extern "C" uint64_t Hlsd86DispatchB(RegFrame86* f) {
    return Hlsd86DispatchCommon(f, (uint64_t)(uintptr_t)g_orig_86da0b);
}


// ---- site 0x1956638 ← sub_40002AF7DF60 ----
static uint64_t (*g_orig_df60)(uint64_t,uint64_t,uint64_t) = nullptr;
static uint64_t Hook_df60(uint64_t a1, uint64_t a2, uint64_t a3) {
    int part = 0; bool active = false;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) { part = 5; active = true; }
    else {
        part = GetValue(1);
        if (IsEnabled(1) && ctv<int>(4) == 1) {
            if ((unsigned)(part - 1) < 4) active = true;
            else if (part == 5) {
                part = ctv<int>(C_PART_CACHE);
                if ((unsigned)(part - 1) >= 5) {
                    part = RandomPart81600(); ctv<int>(C_PART_CACHE) = part; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
                active = part >= 1;
            }
        }
    }
    if (!active) return g_orig_df60(a1,a2,a3);
    if (!is_ptr(a2)) return g_orig_df60(a1,a2,a3);
    uint64_t v61 = 0; int32_t v60 = 0;
    if (!Sub81B50(&v61, &v60, nullptr)) return g_orig_df60(a1,a2,a3);
    uint16_t v22 = 0;
    if (v61) {
        uint64_t v18 = 16ULL + v61;
        uint64_t v63 = 0;
        if (rdv(v18, v63) && v63) {
            uint16_t t = 0;
            if (rdv(v63 + 72ULL, t)) v22 = t;
        }
    }
    if ((Call2(R_1812A20, a2, 0) & 1) != 0) {
        uint64_t v25 = Call2(R_17E8848, a2, 0);
        if (is_ptr(v25)) {
            int32_t v63 = 0; uint16_t v62 = 0;
            bool ok1 = rdv(v25 + 0x18, v63);
            bool ok2 = rdv(v25 + 0x1c, v62);
            if (ok1 && ok2 && v22 && v63 == v60 && v62 == v22) {
                if ((Call2(R_17E836C, a2, 0) & 1) != 0 && (Call2(R_1822A3C, a2, 0) & 1) != 0) {
                    uint64_t v32 = Call2(R_17E8FB0, a2, 0);
                    uint64_t v33 = Call2(R_17E8D18, a2, 0);
                    if (is_ptr(v32) && is_ptr(v33)) {
                        float* v34 = (float*)(v33 + 0x18);
                        float v35 = v34[0], v36 = v34[1], v37 = v34[2];
                        float v38 = sqrtf(v35*v35 + v36*v36 + v37*v37);
                        if (v38 > 0.1f) {
                            float* v40 = (float*)(v32 + 0x18);
                            float v6 = v40[0], v43 = v40[1], v7 = v40[2];
                            float v3, v5, v4;
                            if (v38 >= 0.00001f) { float inv = 1.0f / v38; v3 = v35*inv; v5 = v36*inv; v4 = v37*inv; }
                            else { v4 = 1.0f; v3 = 0.0f; v5 = 0.0f; }
                            if (ctv<int>(20)) {
                                Cand c[16];
                                if (Target81F70(0, part, c, 16, v6, v43, v7, v3, v5, v4) >= 1) {
                                    float v45 = c[0].x - v6, v46 = c[0].y - v43, v47 = c[0].z - v7;
                                    float v48 = sqrtf(v47*v47 + v46*v46 + v45*v45);
                                    float v50, v51, v49;
                                    if (v48 >= 0.00001f) { float inv = 1.0f / v48; v50 = v45*inv; v51 = v46*inv; v49 = v47*inv; }
                                    else { v49 = 1.0f; v50 = 0.0f; v51 = 0.0f; }
                                    float* v53 = (float*)(v33 + 0x18);
                                    v53[0] = v38 * v50; v53[1] = v38 * v51; v53[2] = v38 * v49;
                                    Vec4 q = Quat853E0(v50, v51, v49);
                                    float* v54 = (float*)(v32 + 0x24);
                                    v54[0] = q.x; v54[1] = q.y; v54[2] = q.z; v54[3] = q.w;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return g_orig_df60(a1,a2,a3);
}


// ============================================================================
// 剩余追踪组（2026-12-26）：83560/84A50/F120 及其 helper
// 依据：13_scratch/hlsd_capture/decomp.txt、decomp2.txt、disasm_anon.txt
// ============================================================================

struct alignas(16) TrackOut { uint8_t b[64]; };
static inline float tf(const TrackOut& o, int off) { float v; memcpy(&v, o.b + off, 4); return v; }
static inline int ti(const TrackOut& o, int off) { int v; memcpy(&v, o.b + off, 4); return v; }
static inline void sf(TrackOut& o, int off, float v) { memcpy(o.b + off, &v, 4); }

static void* g_orig_83560a = nullptr;
static void* g_orig_83560b = nullptr;

// 原函数 83560 的 ABI：x0,x1,w2,x8,q0..q7,stack float。x8 是隐藏返回缓冲区。
struct alignas(16) Orig83560Frame {
    uint64_t fn;      // 0
    uint64_t x0;      // 8
    uint64_t x1;      // 16
    uint64_t x2;      // 24
    uint64_t out;     // 32
    uint64_t pad;     // 40
    f4 q[8];          // 48..175
    float st;         // 176
};

extern "C" __attribute__((naked)) uint64_t HlsdCallOrig83560(Orig83560Frame* f) {
    __asm__ __volatile__(
        "stp x29, x30, [sp, #-0x20]!\n"
        "mov x29, sp\n"
        "str x19, [sp, #0x10]\n"
        "mov x19, x0\n"
        "ldr x16, [x19, #0]\n"
        "ldp x0, x1, [x19, #8]\n"
        "ldr x2, [x19, #24]\n"
        "ldr x8, [x19, #32]\n"
        "ldp q0, q1, [x19, #48]\n"
        "ldp q2, q3, [x19, #80]\n"
        "ldp q4, q5, [x19, #112]\n"
        "ldp q6, q7, [x19, #144]\n"
        "sub sp, sp, #0x10\n"
        "ldr w9, [x19, #176]\n"
        "str w9, [sp]\n"
        "blr x16\n"
        "mov sp, x29\n"
        "ldr x19, [sp, #0x10]\n"
        "ldp x29, x30, [sp], #0x20\n"
        "ret\n"
    );
}

static uint64_t CallOrig83560(int flag, uint64_t a1, uint32_t a2, uint64_t a3, void* out,
                               f4 q0, f4 q1, f4 q2, f4 q3, f4 q4, f4 q5, f4 q6, f4 q7, float st) {
    Orig83560Frame f{};
    f.fn = (uint64_t)(flag ? g_orig_83560b : g_orig_83560a);
    if (!f.fn) return 0;
    f.x0 = a1; f.x1 = a2; f.x2 = a3; f.out = (uint64_t)(uintptr_t)out;
    f.q[0] = q0; f.q[1] = q1; f.q[2] = q2; f.q[3] = q3;
    f.q[4] = q4; f.q[5] = q5; f.q[6] = q6; f.q[7] = q7; f.st = st;
    return HlsdCallOrig83560(&f);
}

// ---- sub_40002AF86390：命中点与本地角色/胶囊的几何判定（纯数学） ----
static bool Sub86390(uint64_t a1, f4 q0, f4 q1, f4 q2, f4 q3, f4 q4, f4 q5,
                     float st0, float st1, float st2, float st3, float st4) {
    (void)a1; (void)st3;
    float a2 = q0[0], a3 = q1[0], a4 = q2[0];
    float a5 = q3[0], a6 = q4[0], a7 = q5[0];
    Vec3 local{a2, a3, a4};
    bool v23 = Sub81B50(nullptr, nullptr, &local);
    float v22, v24, v20, v25;
    if (v23) { v22 = local.x; v24 = local.y; v20 = local.z; v25 = 2.86f; }
    else { v22 = a2; v24 = a3; v20 = a4; v25 = 2.38f; }
    float v26 = a5 - v22, v27 = a6 - v24, v28 = a7 - v20;
    if (v26 * v26 + v27 * v27 + v28 * v28 > v25 * v25) return false;
    float v29 = v23 ? 1.5876f : 0.81f;
    if (v26 * v26 + v28 * v28 > v29 || fabsf(a6 - a3) > 0.88f || (v23 && fabsf(a6 - local.y) > 1.82f)) return false;
    float v31 = st0 - a5;
    float v32 = st2 - a7;
    float v33 = sqrtf(v32 * v32 + (v31 * v31 + (st1 - a6) * (st1 - a6)));
    float v34 = 1.0f, v35 = 0.0f, v36 = 0.0f, v37 = 1.0f;
    if (v33 >= 0.00001f) { v36 = v31 * (1.0f / v33); v37 = v32 * (1.0f / v33); }
    float v38 = sqrtf(v36 * v36 + v37 * v37);
    if (v38 > 0.0001f) { v34 = -v37 / v38; v35 = v36 / v38; }
    return fabsf(v26 * v34 + v28 * v35) <= st4;
}

// ---- sub_40002AF85600：沿射线做步进/命中查询 ----
static bool Sub85600(uint64_t a1, uint64_t a2, uint32_t a3, uint32_t a4, uint64_t a5, float* a6,
                     f4 q0, f4 q1, f4 q2, f4 q3, f4 q4, f4 q5, f4 q6, f4 q7, float st) {
    float a7 = q0[0], a8 = q1[0], a9 = q2[0];
    float a10 = q3[0], a11 = q4[0], a12 = q5[0], a13 = q6[0], a15 = st;
    uint64_t v59 = 0;
    Sub81B50(&v59, nullptr, nullptr);
    Vec4 quat = Quat853E0(-a10, -a11, -a12);
    float v52 = (a13 - a15) - 0.02f;
    if (v52 <= 0.0f) return false;
    float v32 = 0.0f;
    int v33 = 0;
    for (;;) {
        float px = a7 - a10 * v32, py = a8 - a11 * v32, pz = a9 - a12 * v32;
        TrackOut out{};
        float stArg = (a4 & 1) ? fminf(q7[0], 0.02f) : 0.0f;
        f4 qq0{px, 0, 0, 0}, qq1{py, 0, 0, 0}, qq2{pz, 0, 0, 0};
        f4 qq3{quat.x, 0, 0, 0}, qq4{quat.y, 0, 0, 0}, qq5{quat.z, 0, 0, 0}, qq6{quat.w, 0, 0, 0};
        CallOrig83560(a4 & 1, a2, a3, a5, &out, qq0, qq1, qq2, qq3, qq4, qq5, qq6, q7, stArg);
        int v35 = ti(out, 40);
        if (!v35) return false;
        float v36 = tf(out, 28);
        float ox = tf(out, 0), oy = tf(out, 4), oz = tf(out, 8);
        float v37 = a10 * (a7 - ox) + a11 * (a8 - oy);
        if (v36 <= 0.02f) v36 = 0.05f;
        float v39 = v32 + v36;
        float v40;
        if (v37 + a12 * (a9 - oz) <= v32 + 0.01f) v40 = v39;
        else v40 = v37 + a12 * (a9 - oz);
        bool accepted = false;
        uint64_t v42 = 0;
        if (g_base) {
            v42 = ((uint64_t (*)(void*, uint64_t))(g_base + R_4C124C8))(&out, 0);
        }
        if (is_ptr(v42)) {
            uint64_t v43 = Call1(R_170E7C8, v42);
            if (is_ptr(v43)) {
                if (v43 == v59) accepted = true;
                else if (Sub86840(v43)) accepted = true;
                else {
                    bool ok45 = (Call2(R_1812A20, v43, 0) & 1) != 0;
                    uint64_t v46 = ok45 ? Call2(R_17E8848, v43, 0) : 0;
                    bool ok46 = is_ptr(v46);
                    bool ok47 = (Call2(R_1822A3C, v43, 0) & 1) != 0;
                    bool ok48 = (Call2(R_182527C, v43, 0) & 1) != 0;
                    if (ok45 && ok46 && (ok47 || ok48)) accepted = true;
                }
            }
        }
        if (!accepted) {
            if (a6) *a6 = fmaxf(a13 - v40, 0.0f);
            return v35 != 0;
        }
        if (v33 <= 8) {
            v32 = v40 + 0.04f;
            ++v33;
            if (v32 < v52) continue;
        }
        return false;
    }
}

// ---- sub_40002AF86560：单点命中确认（递归调用原 83560 函数） ----
static bool Sub86560(uint64_t a1, uint64_t a2, uint32_t a3, uint32_t a4, uint64_t a5, void* a6,
                     f4 q0, f4 q1, f4 q2, f4 q3, f4 q4, f4 q5,
                     float st0, float st1, float st2, float st3, float st4, float st5) {
    float a10 = q3[0], a11 = q4[0], a12 = q5[0];
    float v24 = st0 - a10, v25 = st1 - a11, v27 = st2 - a12;
    float v28 = sqrtf(v27 * v27 + (v24 * v24 + v25 * v25));
    float v37, v38, v36;
    if (v28 >= 0.00001f) { float inv = 1.0f / v28; v37 = v24 * inv; v38 = v25 * inv; v36 = v27 * inv; }
    else { v36 = 1.0f; v37 = 0.0f; v38 = 0.0f; }
    Vec4 quat = Quat853E0(v37, v38, v36);
    TrackOut out{};
    f4 qq0{a10,0,0,0}, qq1{a11,0,0,0}, qq2{a12,0,0,0};
    f4 qq3{quat.x,0,0,0}, qq4{quat.y,0,0,0}, qq5{quat.z,0,0,0}, qq6{quat.w,0,0,0}, qq7{st3,0,0,0};
    CallOrig83560(a4 & 1, a2, a3, a5, &out, qq0, qq1, qq2, qq3, qq4, qq5, qq6, qq7, st4);
    if (!ti(out, 40)) return false;
    uint64_t v42 = ((uint64_t (*)(void*, uint64_t))(g_base + R_4C124C8))(&out, 0);
    if (!is_ptr(v42)) return false;
    uint64_t v45 = Call1(R_170E7C8, v42);
    if (!is_ptr(v45) || !Sub86840(v45)) return false;
    float ox = tf(out, 0), oy = tf(out, 4), oz = tf(out, 8);
    float v46 = ox - a10, v60 = oy - a11, v59 = oz - a12;
    float v47 = sqrtf(v46 * v46 + v60 * v60 + v59 * v59);
    if (v47 <= 0.05f) return false;
    if (!Sub86390(a1, q0, q1, q2, q3, q4, q5, ox, oy, oz, 0.0f, st5)) return false;
    float v52, v53, v51;
    if (v47 >= 0.00001f) { float inv = 1.0f / v47; v52 = v46 * inv; v53 = v60 * inv; v51 = v59 * inv; }
    else { v51 = 1.0f; v52 = 0.0f; v53 = 0.0f; }
    float v62 = 0.0f;
    f4 qq7b{st4,0,0,0};
    f4 oxv{ox,0,0,0}, oyv{oy,0,0,0}, ozv{oz,0,0,0};
    f4 dxv{v52,0,0,0}, dyv{v53,0,0,0}, dzv{v51,0,0,0}, distv{v47,0,0,0};
    bool v55 = Sub85600(a1, a2, a3 | 0x10401, a4 & 1, a5, &v62,
                        oxv, oyv, ozv, dxv, dyv, dzv, distv, qq7b, 0.01f);
    if (!v55) {
        if (a6) memcpy(a6, out.b, 44);
        return true;
    }
    return false;
}

// ---- sub_40002AF85950：沿方向尝试四个候选距离 ----
static bool Sub85950(uint64_t a1, uint64_t a2, uint32_t a3, uint32_t a4, uint64_t a5,
                     float* a6, TrackOut* a7, f4 q0, f4 q1, f4 q2, f4 q3, f4 q4, f4 q5, f4 q6, f4 q7,
                     float st0, float st1) {
    float ox = q0[0], oy = q1[0], oz = q2[0];
    float dx = q3[0], dy = q4[0], dz = q5[0];
    float a14 = q6[0], a15 = q7[0];
    float tx = ox + dx * a15, ty = oy + dy * a15, tz = oz + dz * a15;
    auto tryT = [&](float t) -> bool {
        if (!(t > 0.02f && t < st0 - 0.12f)) return false;
        float px = ox + dx * t, py = oy + dy * t, pz = oz + dz * t;
        f4 c0{px,0,0,0}, c1{py,0,0,0}, c2{pz,0,0,0};
        if (Sub86560(a1, a2, a3, a4, a5, a7, q0, q1, q2, c0, c1, c2,
                     tx, ty, tz, st0 - t, st1, 0.76f)) {
            if (a6) { a6[0] = px; a6[1] = py; a6[2] = pz; }
            return true;
        }
        return false;
    };
    float v19 = 0.14f;
    if (a4 & 1) v19 = fmaxf(st1 + 0.14f, 0.14f);
    float v24 = fmaxf(st1 + 0.22f, 0.24f);
    float v23 = a15 - 0.08f;
    float t = v19 + a14; if (t >= v23) t = v23;
    if (tryT(t)) return true;
    float scratch = (a4 & 1) ? v24 : 0.24f;
    t = scratch + a14; if (t >= v23) t = v23;
    if (tryT(t)) return true;
    t = a14 + 0.34f; if (t >= v23) t = v23;
    if (tryT(t)) return true;
    t = a14 + 0.06f; if (t >= v23) t = v23;
    if (tryT(t)) return true;
    return false;
}

// ---- sub_40002AF85D80：20 组方向偏移表 ----
static const float kHlsdDirTable[20][3] = {
    {0.74f,0.22f,0.18f}, {-0.74f,0.22f,0.18f}, {0.0f,0.62f,0.72f},
    {0.68f,0.55f,0.32f}, {-0.68f,0.55f,0.32f}, {0.76f,0.0f,0.12f},
    {-0.76f,0.0f,0.12f}, {1.18f,0.22f,0.28f}, {-1.18f,0.22f,0.28f},
    {0.0f,0.70f,1.20f}, {0.88f,0.62f,0.82f}, {-0.88f,0.62f,0.82f},
    {1.22f,0.10f,-0.15f}, {-1.22f,0.10f,-0.15f}, {1.10f,0.68f,0.52f},
    {-1.10f,0.68f,0.52f}, {1.22f,0.0f,0.20f}, {-1.22f,0.0f,0.20f},
    {0.0f,-0.35f,1.22f}, {0.72f,-0.30f,0.96f}
};

static bool Sub85D80(uint64_t a1, uint64_t a2, uint32_t a3, uint32_t a4, uint64_t a5,
                     void* a6, uint64_t a7, f4 q0, f4 q1, f4 q2, f4 q3, f4 q4, f4 q5, f4 q6, f4 q7) {
    float a8 = q0[0], a9 = q1[0], a10 = q2[0];
    float a11 = q3[0], a12 = q4[0], a13 = q5[0];
    Vec3 local{a8, a9, a10};
    bool ok = Sub81B50(nullptr, nullptr, &local);
    float v27 = ok ? local.x : a8;
    float v29 = ok ? local.z : a10;
    float v28 = a12 - a9, v30 = a11 - v27, v31 = a13 - v29;
    float v32 = sqrtf(v31 * v31 + (v28 * v28 + v30 * v30));
    float v33 = 0.0f, v34 = 0.0f, v35 = 0.0f, v36 = 1.0f;
    float v50 = a8, v51 = a10, v48 = v29, v49 = v27, v52 = 1.0f;
    if (v32 >= 0.00001f) { float v37 = 1.0f / v32; v34 = v30 * v37; v35 = v28 * v37; v36 = v31 * v37; }
    float v38 = sqrtf(v34 * v34 + v36 * v36);
    if (v38 > 0.0001f) { v34 = v34 / v38; float v39 = -v36; v36 = v36 / v38; v35 = 0.0f; v33 = v34; v52 = v39 / v38; }
    for (int i = 0; i < 20; ++i) {
        float t0 = kHlsdDirTable[i][0], t1 = kHlsdDirTable[i][1], t2 = kHlsdDirTable[i][2];
        float cy = (a9 + t1) + v35 * t2;
        float cz = (v48 + v33 * t0) + v36 * t2;
        float cx = (v49 + v52 * t0) + v34 * t2;
        (void)v50; (void)v51;
        f4 c0{cx,0,0,0}, c1{cy,0,0,0}, c2{cz,0,0,0};
        if (Sub86560(a1, a2, a3, a4 & 1, a5, (void*)(uintptr_t)a7, q0, q1, q2, c0, c1, c2,
                     q3[0], q4[0], q5[0], q6[0], q7[0], 0.76f)) {
            if (a6) { float* p = (float*)a6; p[0] = cx; p[1] = cy; p[2] = cz; }
            return true;
        }
    }
    return false;
}

// ---- sub_40002AF85FE0：二分 + 三个偏移候选 ----
static const float kHlsdOffsets[3] = {0.28f, 0.16f, 0.06f};
static Vec3 Sub85FE0(uint64_t a1, uint64_t a2, uint32_t a3, uint32_t a4, uint64_t a5, void* a6,
                     f4 q0, f4 q1, f4 q2, f4 q3, f4 q4, f4 q5, f4 q6, f4 q7,
                     float st0, float st1, float st2, float st3, float st4, float st5,
                     float st6, float st7, float st8) {
    (void)q6;
    float v45 = q0[0], v46 = q1[0], v48 = q2[0];
    float a10 = q3[0], a11 = q4[0], a12 = q5[0];
    float v26 = st7, v25 = st6;
    int v33 = 0;
    auto targetOk = [&](TrackOut& out) -> bool {
        if (!ti(out, 40)) return false;
        uint64_t v34 = ((uint64_t (*)(void*, uint64_t))(g_base + R_4C124C8))(&out, 0);
        if (!is_ptr(v34)) return false;
        uint64_t v35 = Call1(R_170E7C8, v34);
        return is_ptr(v35) && Sub86840(v35);
    };
    auto tryCall = [&](float t, TrackOut& out) -> bool {
        float px = v45 + a10 * t, py = v46 + a11 * t, pz = v48 + a12 * t;
        f4 p0{px,0,0,0}, p1{py,0,0,0}, p2{pz,0,0,0};
        f4 s0{st0,0,0,0}, s1{st1,0,0,0}, s2{st2,0,0,0}, s3{st3,0,0,0}, s7{st4 - t,0,0,0};
        CallOrig83560(a4 & 1, a2, a3, a5, &out, p0, p1, p2, s0, s1, s2, s3, s7, st5);
        return targetOk(out);
    };
    if (st7 - st6 > 0.06f) {
        for (;;) {
            float mid = (v26 + v25) * 0.5f;
            bool attempted = false;
            if (!(mid >= st4 - 0.12f || mid <= 0.03f || mid >= st8 - 0.12f)) {
                TrackOut out{};
                if (tryCall(mid, out)) {
                    if (a6) memcpy(a6, out.b, 44);
                    v26 = mid;
                    attempted = true;
                    if (v33 > 6) break;
                } else {
                    v25 = mid;
                    if (v33 > 6) break;
                }
            } else {
                v25 = mid;
                if (v33 > 6) break;
            }
            (void)attempted;
            ++v33;
            if (!((v26 - v25) > 0.06f)) break;
        }
    }
    for (int i = 0; i < 3; ++i) {
        float t = v26 + kHlsdOffsets[i];
        if (t < st4 - 0.1f && t > v26 + 0.03f && t < st8 - 0.1f) {
            TrackOut out{};
            if (tryCall(t, out)) {
                if (a6) memcpy(a6, out.b, 44);
                return Vec3{v45 + a10 * t, v46 + a11 * t, v48 + a12 * t};
            }
        }
    }
    return Vec3{v45 + a10 * v26, v46 + a11 * v26, v48 + a12 * v26};
}

// ---- sub_40002AF84A50：命中后的方向/距离/多段候选扫描 ----
static uint64_t Sub84A50(uint64_t a1, uint64_t a2, uint32_t a3, uint32_t a4, uint64_t a5, uint32_t a6,
                         float* a7, uint8_t* a8, TrackOut* a9,
                         float a10, float a11, float a12,
                         f4 a13, f4 a14, f4 a15, f4 a16, float a17, float a18) {
    float tx = a13[0], ty = a14[0], tz = a15[0], td = a16[0];
    float v21 = tx - a10, v22 = ty - a11, v25 = tz - a12;
    float v26 = sqrtf(v25 * v25 + (v21 * v21 + v22 * v22));
    float v20, v38, v19;
    if (v26 >= 0.00001f) { float v39 = 1.0f / v26; v20 = v21 * v39; v38 = v22 * v39; v19 = v25 * v39; }
    else { v19 = 1.0f; v20 = 0.0f; v38 = 0.0f; }
    Vec4 quat = Quat853E0(v20, v38, v19);
    f4 qo0{a10,0,0,0}, qo1{a11,0,0,0}, qo2{a12,0,0,0};
    f4 qq3{quat.x,0,0,0}, qq4{quat.y,0,0,0}, qq5{quat.z,0,0,0}, qq6{quat.w,0,0,0};
    f4 qq7{a17,0,0,0};
    TrackOut v125{};
    CallOrig83560(a4 & 1, a2, a3, a5, &v125, qo0, qo1, qo2, qq3, qq4, qq5, qq6, qq7, a18);
    bool v45 = ti(v125, 40) != 0;
    uint64_t result = 0;
    if (v45) {
        uint64_t r = ((uint64_t (*)(void*, uint64_t))(g_base + R_4C124C8))(&v125, 0);
        if (is_ptr(r)) { uint64_t p = Call1(R_170E7C8, r); result = Sub86840(p) ? 1 : 0; }
        v45 = false;
        float d = tf(v125, 28);
        if (d > 0.02f && (result & 1) == 0) v45 = d < (td - 0.05f);
    }
    if (a8) *a8 = v45 ? 1 : 0;
    if (a7) { a7[0] = a10; a7[1] = a11; a7[2] = a12; }
    if (v45) {
        uint32_t parts[2] = {a3, a3 | 0x10401u};
        int np = ((~a3 & 0x10401u) != 0) ? 2 : 1;
        f4 tq0{tx,0,0,0}, tq1{ty,0,0,0}, tq2{tz,0,0,0};
        f4 dq0{v20,0,0,0}, dq1{v38,0,0,0}, dq2{v19,0,0,0};
        f4 q6v{td,0,0,0}, q7v{a18,0,0,0};
        for (int pi = 0; pi < np; ++pi) {
            uint32_t v54 = parts[pi];
            float v121 = 0.0f;
            if (Sub85600(a1, a2, v54, a4 & 1, a5, &v121, tq0, tq1, tq2, dq0, dq1, dq2, q6v, q7v, 0.01f)) {
                memset(a9, 0, 44);
                float v127x = a10, v127y = a11, v127z = a12;
                f4 v121v{v121,0,0,0};
                if (Sub85950(a1, a2, a3, a4 & 1, a5, &v127x, a9, qo0, qo1, qo2, dq0, dq1, dq2,
                             v121v, q6v, a17, a18)) {
                    float ox = tf(*a9, 0), oy = tf(*a9, 4), oz = tf(*a9, 8);
                    sf(*a9, 28, sqrtf((ox - a10) * (ox - a10) + (oy - a11) * (oy - a11) + (oz - a12) * (oz - a12)));
                    if (a7) { a7[0] = v127x; a7[1] = v127y; a7[2] = v127z; }
                    if (a6 & 1) {
                        ctv<float>(C_AIM_X) = v127x; ctv<float>(C_AIM_Y) = v127y; ctv<float>(C_AIM_Z) = v127z;
                        ctv<uint64_t>(C_AIM_TIME) = NowNs(); ctv<int>(C_AIM_STATE) = 1;
                    }
                    return 1;
                }
            }
        }
        TrackOut v120{};
        float v121x = a10, v121y = a11, v121z = a12;
        f4 hiddenQ7{0,0,0,0};
        f4 q6d{a14[0],0,0,0};
        bool ok85d = Sub85D80(a1, a2, a3, a4 & 1, a5, &v121x, (uint64_t)(uintptr_t)&v120,
                              qo0, qo1, qo2, tq0, tq1, tq2, q6d, hiddenQ7);
        if (ok85d) {
            float ox = tf(v120, 0), oy = tf(v120, 4), oz = tf(v120, 8);
            sf(v120, 28, sqrtf((ox - a10) * (ox - a10) + (oy - a11) * (oy - a11) + (oz - a12) * (oz - a12)));
            if (a7) { a7[0] = v121x; a7[1] = v121y; a7[2] = v121z; }
            if (a6 & 1) {
                ctv<float>(C_AIM_X) = v121x; ctv<float>(C_AIM_Y) = v121y; ctv<float>(C_AIM_Z) = v121z;
                ctv<uint64_t>(C_AIM_TIME) = NowNs(); ctv<int>(C_AIM_STATE) = 1;
            }
            memcpy(a9->b, v120.b, 44);
            return 1;
        }
        // fallback：沿方向做 12 次扫描，再进入 85FE0/86390/86560
        float v70 = (a4 & 1) ? fmaxf(a18 + 0.24f, 0.34f) : 0.3f;
        float v71 = 0.0f;
        float v102 = td - 0.2f;
        float v107 = td - 0.08f;
        float v72 = (a4 & 1) ? fmaxf(a18 + 0.28f, 0.45f) : 0.45f;
        float v59 = tf(v125, 0), v60 = tf(v125, 4), v61 = tf(v125, 8);
        int v73 = 0, v74 = 12;
        float v101 = v72;
        float v109 = v70 * v38, v111 = v70 * v20, v108 = v70 * v19;
        for (;;) {
            v59 += v111; v60 += v109; v61 += v108;
            float v75 = v20 * (v59 - a10) + v38 * (v60 - a11) + v19 * (v61 - a12);
            if (v75 <= v71 + 0.05f) {
                float v76 = v102 - v71;
                if (v76 <= 0.06f) break;
                if (v101 <= v76) v76 = v101;
                v75 = v71 + v76;
                v59 = a10 + v20 * v75; v60 = a11 + v38 * v75; v61 = a12 + v19 * v75;
            }
            if (v75 >= a17 - 0.1f || v75 > 2.85f || v75 >= v107) break;
            float prevx = v59, prevy = v60, prevz = v61;
            f4 c0{v59,0,0,0}, c1{v60,0,0,0}, c2{v61,0,0,0}, cq7{a17 - v75,0,0,0};
            CallOrig83560(a4 & 1, a2, a3, a5, a9, c0, c1, c2, qq3, qq4, qq5, qq6, cq7, a18);
            if (ti(*a9, 40)) {
                v59 = tf(*a9, 0); v60 = tf(*a9, 4); v61 = tf(*a9, 8);
                uint64_t r = ((uint64_t (*)(void*, uint64_t))(g_base + R_4C124C8))(a9, 0);
                bool tv = false;
                if (is_ptr(r)) { uint64_t p = Call1(R_170E7C8, r); tv = is_ptr(p) && Sub86840(p); }
                if (tv) {
                    f4 p0{v59,0,0,0}, p1{v60,0,0,0}, p2{v61,0,0,0};
                    f4 s0{quat.x,0,0,0}, s1{quat.y,0,0,0}, s2{quat.z,0,0,0}, s3{quat.w,0,0,0};
                    float low = (tf(v125, 28) > td) ? tf(v125, 28) : 0.0f;
                    f4 zeroq{0,0,0,0};
                    Vec3 P = Sub85FE0(a1, a2, a3, a4 & 1, a5, a9, qo0, qo1, qo2, dq0, dq1, dq2,
                                      zeroq, zeroq, quat.x, quat.y, quat.z, quat.w, a17, a18, low, v75, td);
                    f4 p3{P.x,0,0,0}, p4{P.y,0,0,0}, p5{P.z,0,0,0};
                    if (!Sub86390(a1, qo0, qo1, qo2, p3, p4, p5, v59, v60, v61, 0.0f, 0.76f)) break;
                    if (!Sub86560(a1, a2, a3, a4 & 1, a5, a9, qo0, qo1, qo2, p3, p4, p5,
                                   v59, v60, v61, a17, a18, 0.76f)) break;
                    float ox = tf(*a9, 0), oy = tf(*a9, 4), oz = tf(*a9, 8);
                    sf(*a9, 28, sqrtf((ox - a10) * (ox - a10) + (oy - a11) * (oy - a11) + (oz - a12) * (oz - a12)));
                    if (a7) { a7[0] = P.x; a7[1] = P.y; a7[2] = P.z; }
                    if (a6 & 1) {
                        ctv<float>(C_AIM_X) = P.x; ctv<float>(C_AIM_Y) = P.y; ctv<float>(C_AIM_Z) = P.z;
                        ctv<uint64_t>(C_AIM_TIME) = NowNs(); ctv<int>(C_AIM_STATE) = 1;
                    }
                    return 1;
                }
                v73 = 0;
            } else {
                v59 = prevx; v60 = prevy; v61 = prevz;
                if (v73 > 1) break;
                ++v73;
            }
            if (--v74 == 0) break;
            v71 = v75;
        }
    } else if (a6 & 1) {
        ctv<int>(C_AIM_STATE) = 0;
    }
    memcpy(a9->b, v125.b, 44);
    return result & 1;
}

// ---- sub_40002AF83560：追踪主函数（slot4 未下发，v29 恒为 false） ----
static uint64_t Sub83560(uint64_t a1, uint64_t a2, uint32_t a3, uint32_t a4, uint64_t a5, void* a6,
                         f4 q0, f4 q1, f4 q2, float s3, float s4, float s5, float s6, float s7, float s8) {
    float a7 = q0[0], a8 = q1[0], a9 = q2[0];
    float a10 = s3, a11 = s4, a12 = s5, a13 = s6, a14 = s7, a15 = s8;
    int v177 = 0;
    if (a1) {
        if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) v177 = 5;
        else {
            v177 = GetValue(1);
            if (!IsEnabled(1) || ctv<int>(4) != 1) v177 = 0;
            else if ((unsigned)(v177 - 1) >= 4) {
                if (v177 != 5) v177 = 0;
                else {
                    v177 = ctv<int>(C_PART_CACHE);
                    if ((unsigned)(v177 - 1) >= 5) {
                        v177 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v177; ctv<uint64_t>(C_PART_TIME) = NowNs();
                    }
                }
            }
        }
    }
    bool v29 = (GetValue(4) >= 1 && IsEnabled(4) && ctv<int>(16) == 1);
    int v30 = g_depth, v31 = g_depth2;
    f4 qq3{a10,0,0,0}, qq4{a11,0,0,0}, qq5{a12,0,0,0}, qq6{a13,0,0,0}, qq7{a14,0,0,0};
    auto origCall = [&](void* out, f4 b0, f4 b1, f4 b2, f4 b3, f4 b4) -> uint64_t {
        return CallOrig83560(a4 & 1, a2, a3, a5, out, q0, q1, q2, b0, b1, b2, b3, b4, a15);
    };
    auto targetCheck = [&](const TrackOut& out) -> bool {
        uint64_t r = ((uint64_t (*)(void*, uint64_t))(g_base + R_4C124C8))((void*)&out, 0);
        if (!is_ptr(r)) return false;
        uint64_t p = Call1(R_170E7C8, r);
        return is_ptr(p) && Sub86840(p);
    };
    if (v30 < 1) {
        if (v177 < 1 || v31 < 1) return origCall(a6, qq3, qq4, qq5, qq6, qq7);
    } else {
        if (is_ptr(a2)) ctv<uint64_t>(C_LAST_OBJ) = a2;
        if (v177 <= 0) return origCall(a6, qq3, qq4, qq5, qq6, qq7);
    }
    (void)v29;
    uint64_t now = NowNs();
    bool cacheValid = ctv<int>(C_CD_VALID) != 0 && ctv<int>(C_CD_PART) == v177
                      && now >= ctv<uint64_t>(C_CD_TIME) && now - ctv<uint64_t>(C_CD_TIME) <= 0x17D783FULL;
    if (cacheValid) {
        Vec4 q = Quat853E0(ctv<float>(C_CD_X) - a7, ctv<float>(C_CD_Y) - a8, ctv<float>(C_CD_Z) - a9);
        TrackOut out{};
        f4 q3{q.x,0,0,0}, q4{q.y,0,0,0}, q5{q.z,0,0,0}, q6{q.w,0,0,0};
        uint64_t r = origCall(&out, q3, q4, q5, q6, qq7);
        if (v30 >= 1 && ti(out, 40)) {
            ctv<float>(C_AC_X) = tf(out, 0); ctv<float>(C_AC_Y) = tf(out, 4); ctv<float>(C_AC_Z) = tf(out, 8);
            ctv<int>(C_AC_VALID) = 1; ctv<uint64_t>(C_AC_TIME) = NowNs();
        }
        if (a6) memcpy(a6, out.b, 44);
        return r;
    }
    float v44, v45, v46;
    if (g_normValid) { v44 = g_normDir.x; v45 = g_normDir.y; v46 = g_normDir.z; }
    else {
        float v48 = (a10 * a12 + a13 * a11) * 2.0f;
        float v49 = (a11 * a12 - a13 * a10) * 2.0f;
        float v50 = 1.0f - 2.0f * (a10 * a10 + a11 * a11);
        float v51 = sqrtf(v50 * v50 + (v48 * v48 + v49 * v49));
        v44 = 0.0f; v45 = 0.0f; v46 = 1.0f;
        if (v51 >= 0.00001f) { float inv = 1.0f / v51; v44 = v48 * inv; v45 = v49 * inv; v46 = v50 * inv; }
    }
    Cand cands[16];
    int count = Target81F70(a1, v177, cands, 16, a7, a8, a9, v44, v45, v46);
    if (count < 1) return origCall(a6, qq3, qq4, qq5, qq6, qq7);
    int n = count >= 8 ? 8 : count;
    TrackOut v195{};
    for (int i = 0; i < n; ++i) {
        float v75 = cands[i].x, v76 = cands[i].y, v77 = cands[i].z;
        Vec4 q = Quat853E0(v75 - a7, v76 - a8, v77 - a9);
        f4 q3{q.x,0,0,0}, q4{q.y,0,0,0}, q5{q.z,0,0,0}, q6{q.w,0,0,0};
        TrackOut* out = (TrackOut*)a6;
        uint64_t r = origCall(out, q3, q4, q5, q6, qq7);
        if (i == 0) memcpy(v195.b, out->b, 44);
        float v84 = tf(*out, 0), v85 = tf(*out, 4), v86 = tf(*out, 8);
        int valid = ti(*out, 40);
        float v87 = tf(*out, 28);
        float ddx = v84 - v75, ddy = v85 - v76, ddz = v86 - v77;
        bool accept = !valid || v87 <= 0.05f || (ddx * ddx + ddy * ddy + ddz * ddz) <= 2.25f
                      || v87 >= (cands[i].dist - 1.45f) || targetCheck(*out);
        if (accept) {
            if (v30 >= 1) {
                uint64_t t = NowNs();
                ctv<float>(C_CD_X) = v75; ctv<float>(C_CD_Y) = v76; ctv<float>(C_CD_Z) = v77;
                ctv<int>(C_CD_PART) = v177; ctv<int>(C_CD_VALID) = 1; ctv<uint64_t>(C_CD_TIME) = t;
                ctv<int>(C_AIM_STATE) = 0;
                ctv<float>(C_AC_X) = v84; ctv<float>(C_AC_Y) = v85; ctv<float>(C_AC_Z) = v86;
                ctv<int>(C_AC_VALID) = 1; ctv<uint64_t>(C_AC_TIME) = t;
            }
            return r;
        }
    }
    if (v30 >= 1) {
        uint64_t t = NowNs();
        ctv<float>(C_CD_X) = cands[0].x; ctv<float>(C_CD_Y) = cands[0].y; ctv<float>(C_CD_Z) = cands[0].z;
        ctv<int>(C_CD_PART) = v177; ctv<int>(C_CD_VALID) = 1; ctv<uint64_t>(C_CD_TIME) = t;
        ctv<int>(C_AIM_STATE) = 0; ctv<int>(C_AC_VALID) = 0;
    }
    if (a6) memcpy(a6, v195.b, 44);
    return 0;
}

// ---- site 0x1715a18 ← sub_40002AF7F120（slot4 未下发，v25 恒为 false） ----
typedef uint64_t (*OrigF120Fn)(uint64_t, uint64_t, uint32_t, uint64_t, f4, f4, f4, f4, f4, f4, f4);
static OrigF120Fn g_orig_f120 = nullptr;
static uint64_t SubF120(uint64_t a1, uint64_t a2, uint32_t a3, uint64_t a4,
                        f4 a5, f4 a6, f4 a7, f4 a8, f4 a9, f4 a10, f4 a11) {
    float originx = a5[0], originy = a6[0], originz = a7[0];
    float qx = a8[0], qy = a9[0], qz = a10[0], qw = a11[0];
    int v24 = 0;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) v24 = 5;
    else {
        v24 = GetValue(1);
        if (!IsEnabled(1) || ctv<int>(4) != 1) v24 = 0;
        else if ((unsigned)(v24 - 1) >= 4) {
            if (v24 != 5) v24 = 0;
            else {
                v24 = ctv<int>(C_PART_CACHE);
                if ((unsigned)(v24 - 1) >= 5) {
                    v24 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v24; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
            }
        }
    }
    bool v25 = (GetValue(4) >= 1 && IsEnabled(4) && ctv<int>(16) == 1);
    (void)v25;
    if (v24 >= 1 && g_depth >= 1) {
        float dx, dy, dz;
        if (g_normValid) { dx = g_normDir.x; dy = g_normDir.y; dz = g_normDir.z; }
        else {
            float v32 = qx * qz + qw * qy;
            float v33 = qy * qz - qw * qx;
            float v34 = v32 + v32, v35 = v33 + v33;
            float v36 = 1.0f - 2.0f * (qx * qx + qy * qy);
            float v37 = sqrtf(v36 * v36 + (v34 * v34 + v35 * v35));
            dx = 0.0f; dy = 0.0f; dz = 1.0f;
            if (v37 >= 0.00001f) { float inv = 1.0f / v37; dx = v34 * inv; dy = v35 * inv; dz = v36 * inv; }
        }
        if (ctv<int>(20)) {
            uint64_t now = NowNs();
            bool have = false;
            float tx = 0, ty = 0, tz = 0;
            if (ctv<int>(C_CD_VALID) && ctv<int>(C_CD_PART) == v24) {
                uint64_t t = ctv<uint64_t>(C_CD_TIME);
                if (now >= t && now - t <= 0x17D783FULL) {
                    tx = ctv<float>(C_CD_X); ty = ctv<float>(C_CD_Y); tz = ctv<float>(C_CD_Z); have = true;
                }
            }
            if (!have) {
                Cand cands[16];
                int n = Target81F70(a1, v24, cands, 16, originx, originy, originz, dx, dy, dz);
                if (n >= 1) {
                    tx = cands[0].x; ty = cands[0].y; tz = cands[0].z; have = true;
                    ctv<int>(C_CD_PART) = v24; ctv<uint64_t>(C_CD_TIME) = now;
                    ctv<float>(C_CD_X) = tx; ctv<float>(C_CD_Y) = ty; ctv<float>(C_CD_Z) = tz; ctv<int>(C_CD_VALID) = 1;
                }
            }
            if (have) {
                Vec4 q = Quat853E0(tx - originx, ty - originy, tz - originz);
                qx = q.x; qy = q.y; qz = q.z; qw = q.w;
                ctv<float>(C_AC_X) = tx; ctv<float>(C_AC_Y) = ty; ctv<float>(C_AC_Z) = tz;
                ctv<int>(C_AC_VALID) = 1; ctv<uint64_t>(C_AC_TIME) = now;
            }
        }
    }
    if (!g_orig_f120) return 0;
    f4 o0{originx,0,0,0}, o1{originy,0,0,0}, o2{originz,0,0,0};
    f4 n3{qx,0,0,0}, n4{qy,0,0,0}, n5{qz,0,0,0}, n6{qw,0,0,0};
    uint64_t r = g_orig_f120(a1, a2, a3, a4, o0, o1, o2, n3, n4, n5, n6);
    return r & 1;
}
static uint64_t Hook_f120(uint64_t a1, uint64_t a2, uint32_t a3, uint64_t a4,
                          f4 a5, f4 a6, f4 a7, f4 a8, f4 a9, f4 a10, f4 a11) {
    return SubF120(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11);
}

// 83560 两个入口：捕获原 ABI 的 x0,x1,x2,x8,q0..q7，再进入 Sub83560。
struct alignas(16) Frame83560 {
    uint64_t x30;  // 0
    uint64_t x0;   // 8
    uint64_t x1;   // 16
    uint64_t x2;   // 24
    uint64_t x8;   // 32
    uint64_t pad;  // 40
    f4 q[8];       // 48..175
    float st;      // 176：入口原始栈参数（site B 使用；site A 按 7CAA0 置 0）
};
extern "C" __attribute__((naked)) void Hlsd83560EntryA() {
    __asm__ __volatile__(
        "sub sp, sp, #0x100\n"
        "stp x30, x0, [sp, #0]\n"
        "stp x1, x2, [sp, #16]\n"
        "str x8, [sp, #32]\n"
        "stp q0, q1, [sp, #48]\n"
        "stp q2, q3, [sp, #80]\n"
        "stp q4, q5, [sp, #112]\n"
        "stp q6, q7, [sp, #144]\n"
        "str wzr, [sp, #176]\n"
        "mov x0, sp\n"
        "bl Hlsd83560DispatchA\n"
        "ldr x30, [sp, #0]\n"
        "add sp, sp, #0x100\n"
        "ret\n"
    );
}
extern "C" __attribute__((naked)) void Hlsd83560EntryB() {
    __asm__ __volatile__(
        "sub sp, sp, #0x100\n"
        "stp x30, x0, [sp, #0]\n"
        "stp x1, x2, [sp, #16]\n"
        "str x8, [sp, #32]\n"
        "stp q0, q1, [sp, #48]\n"
        "stp q2, q3, [sp, #80]\n"
        "stp q4, q5, [sp, #112]\n"
        "stp q6, q7, [sp, #144]\n"
        "ldr s0, [sp, #0x100]\n"
        "str s0, [sp, #176]\n"
        "mov x0, sp\n"
        "bl Hlsd83560DispatchB\n"
        "ldr x30, [sp, #0]\n"
        "add sp, sp, #0x100\n"
        "ret\n"
    );
}
extern "C" __attribute__((naked)) uint64_t HlsdCallRaw83560(uint64_t fn, Frame83560* f) {
    __asm__ __volatile__(
        "stp x29, x30, [sp, #-0x20]!\n"
        "mov x29, sp\n"
        "str x19, [sp, #0x10]\n"
        "mov x16, x0\n"
        "mov x19, x1\n"
        "ldp x0, x1, [x19, #8]\n"
        "ldr x2, [x19, #24]\n"
        "ldr x8, [x19, #32]\n"
        "ldp q0, q1, [x19, #48]\n"
        "ldp q2, q3, [x19, #80]\n"
        "ldp q4, q5, [x19, #112]\n"
        "ldp q6, q7, [x19, #144]\n"
        "sub sp, sp, #0x10\n"
        "ldr w9, [x19, #176]\n"
        "str w9, [sp]\n"
        "blr x16\n"
        "mov sp, x29\n"
        "ldr x19, [sp, #0x10]\n"
        "ldp x29, x30, [sp], #0x20\n"
        "ret\n"
    );
}
extern "C" uint64_t Hlsd83560DispatchA(Frame83560* f) {
    if (g_part.load(std::memory_order_relaxed) == 0) return HlsdCallRaw83560((uint64_t)(uintptr_t)g_orig_83560a, f);
    return Sub83560((uint64_t)(uintptr_t)g_ctx, f->x0, (uint32_t)f->x1, 0, f->x2, (void*)(uintptr_t)f->x8,
                    f->q[0], f->q[1], f->q[2], f->q[3][0], f->q[4][0], f->q[5][0], f->q[6][0], f->q[7][0], 0.0f);
}
extern "C" uint64_t Hlsd83560DispatchB(Frame83560* f) {
    if (g_part.load(std::memory_order_relaxed) == 0) return HlsdCallRaw83560((uint64_t)(uintptr_t)g_orig_83560b, f);
    return Sub83560((uint64_t)(uintptr_t)g_ctx, f->x0, (uint32_t)f->x1, 1, f->x2, (void*)(uintptr_t)f->x8,
                    f->q[0], f->q[1], f->q[2], f->q[3][0], f->q[4][0], f->q[5][0], f->q[6][0], f->q[7][0], f->st);
}

// ---- site 0x177e480 ← sub_40002AF7CD40 ----
struct B24 { uint64_t a, b, c; };
typedef uint64_t (*OrigCd40)(uint64_t, uint32_t, void*, void*, void*, void*, void*, uint64_t, float, float, float, f4, f4, f4, f4);
static OrigCd40 g_orig_cd40 = nullptr;
static uint64_t Hook_cd40(uint64_t a1, uint32_t a2, int32_t* a3, int32_t* a4, void* a5, void* a6, void* a7, uint64_t a8,
                          float a9, float a10, float a11, f4 a12, f4 a13, f4 a14, f4 a15) {
    (void)a15;
    int v28 = 0; bool v33 = false;
    if (GetValue(2) >= 1 && IsEnabled(2) && ctv<int>(8) == 1) v28 = 5;
    else {
        v28 = GetValue(1);
        if (!IsEnabled(1) || ctv<int>(4) != 1) v28 = 0;
        else if ((unsigned)(v28 - 1) >= 4) {
            if (v28 != 5) v28 = 0;
            else {
                v28 = ctv<int>(C_PART_CACHE);
                if ((unsigned)(v28 - 1) >= 5) {
                    v28 = RandomPart81600(); ctv<int>(C_PART_CACHE) = v28; ctv<uint64_t>(C_PART_TIME) = NowNs();
                }
            }
        }
    }
    if (GetValue(4) >= 1 && IsEnabled(4)) v33 = (ctv<int>(16) == 1);
    bool v38 = (v28 > 0 || v33) ? IsLocal81260(a1) : false;

    float o12 = a12[0], o13 = a13[0], o14 = a14[0];
    if (g_normValid) { a14[0] = g_normDir.x; a12[0] = g_normDir.y; a13[0] = g_normDir.z; }
    else {
        float n = sqrtf(a14[0]*a14[0] + a12[0]*a12[0] + a13[0]*a13[0]);
        if (n >= 0.00001f) {
            float inv = 1.0f / n;
            float n12 = o13 * inv, n13 = o14 * inv, n14 = o12 * inv;
            a12[0] = n12; a13[0] = n13; a14[0] = n14;
        } else { a12[0] = 0.0f; a13[0] = 1.0f; a14[0] = 0.0f; }
    }
    uint64_t v48 = NowNs();
    bool v49 = false;
    if (v33 && v38) {
        if (ctv<int>(C_AIM_STATE) && a3[3] >= 1 && a4[3] >= 1 && *(uint64_t*)a4 != 0) {
            uint64_t t = ctv<uint64_t>(C_AIM_TIME);
            if (v48 >= t && v48 - t < 0xBEBC200ULL) {
                a9 = ctv<float>(C_AIM_X); a10 = ctv<float>(C_AIM_Y); a11 = ctv<float>(C_AIM_Z);
                v49 = true;
            }
        }
    }
    float v108 = a9, v107 = a11;
    uint64_t v63 = 0; bool v64 = false; float v65 = 0, v66 = 0;
    bool usedNew = false; float nx = 0, ny = 0, nz = 0;
    bool activeEntered = ((v28 >= 1 || v49) && a3[3] >= 1);
    if (activeEntered) {
        bool have = false; float tx = 0, ty = 0, tz = 0;
        if (ctv<int>(C_AC_VALID)) {
            uint64_t t = ctv<uint64_t>(C_AC_TIME);
            if (v48 >= t && v48 - t < 0xBEBC200ULL) { tx = ctv<float>(C_AC_X); ty = ctv<float>(C_AC_Y); tz = ctv<float>(C_AC_Z); have = true; }
        }
        if (!have && ctv<int>(C_CD_VALID)) {
            uint64_t t = ctv<uint64_t>(C_CD_TIME);
            if (v48 >= t && v48 - t < 0xBEBC200ULL) { tx = ctv<float>(C_CD_X); ty = ctv<float>(C_CD_Y); tz = ctv<float>(C_CD_Z); have = true; }
        }
        if (have) {
            float v74 = tx - a9, v75 = ty - a10, v76 = tz - a11;
            float v77 = v74*v74 + v75*v75 + v76*v76;
            if (v77 > 0.0001f) {
                float v79 = 1.0f / sqrtf(v77);
                nx = v74 * v79; ny = v75 * v79; nz = v76 * v79; usedNew = true;
                int v80 = ctv<int>(7740); int offYaw = ctv<int>(7724); int offPitch = ctv<int>(7728); int offExtra = ctv<int>(7732);
                if (v80 >= 1 && offYaw >= 1 && offPitch >= 1) {
                    uint64_t v84 = 0;
                    if (rdv(a1 + (uint64_t)v80, v84) && is_ptr(v84)) {
                        uint32_t oldYaw = 0, oldPitch = 0;
                        bool ok1 = rdv(v84 + (uint64_t)offYaw, oldYaw);
                        bool ok2 = rdv(v84 + (uint64_t)offPitch, oldPitch);
                        if (ok1 && ok2) {
                            float yaw = atan2f(nx, nz) * 57.296f;
                            float pitch = asinf(fmaxf(fminf(ny, 0.999f), -0.999f)) * -57.296f;
                            v63 = v84; v64 = true; v65 = (float&)oldYaw; v66 = (float&)oldPitch;
                            *(float*)(v84 + (uint64_t)offYaw) = yaw;
                            *(float*)(v84 + (uint64_t)offPitch) = pitch;
                            if (offExtra >= 1) *(float*)(v84 + (uint64_t)offExtra) = yaw + 1.0f;
                        }
                    }
                }
            }
        }
    }
    float ox, oy, oz;
    if (usedNew) { ox = nx; oy = ny; oz = nz; }
    else if (activeEntered || (v38 && g_normValid)) { ox = a14[0]; oy = a12[0]; oz = a13[0]; }
    else { ox = o12; oy = o13; oz = o14; }

    B24 b3, b4, b5, b6, b7;
    memcpy(&b3, a3, 24); memcpy(&b4, a4, 24); memcpy(&b5, a5, 24); memcpy(&b6, a6, 24); memcpy(&b7, a7, 24);
    f4 q3 = {ox, 0, 0, 0}, q4 = {oy, 0, 0, 0}, q5 = {oz, 0, 0, 0}, q6 = {a10, 0, 0, 0};
    uint64_t result = g_orig_cd40(a1, a2, &b3, &b4, &b5, &b6, &b7, a8, v108, a10, v107, q3, q4, q5, q6);
    if (v63 && v64) {
        int offYaw = ctv<int>(7724); int offPitch = ctv<int>(7728);
        *(float*)(v63 + (uint64_t)offYaw) = v65;
        *(float*)(v63 + (uint64_t)offPitch) = v66;
    }
    if (v38) ctv<int>(C_AIM_STATE) = 0;
    return result;
}

static void install_core(uintptr_t base) {
    g_base = base;
    init_ctx_constants();
    int r0 = DobbyHook((void*)(base + SITE_7BF90), (void*)Hook_7bf90, (void**)&g_orig_7bf90);
    int r1 = DobbyHook((void*)(base + SITE_81790A), (void*)Hook_81790a, (void**)&g_orig_81790a);
    int r2 = DobbyHook((void*)(base + SITE_81790B), (void*)Hook_81790b, (void**)&g_orig_81790b);
    int r3 = DobbyHook((void*)(base + SITE_C820), (void*)Hook_c820, (void**)&g_orig_c820);
    int r4 = DobbyHook((void*)(base + SITE_E9A0), (void*)Hook_e9a0, (void**)&g_orig_e9a0);
    int r5 = DobbyHook((void*)(base + SITE_E6C0), (void*)Hook_e6c0, (void**)&g_orig_e6c0);
    int r6 = DobbyHook((void*)(base + SITE_EE40), (void*)Hook_ee40, (void**)&g_orig_ee40);
    int r7 = DobbyHook((void*)(base + SITE_EAF0), (void*)Hook_eaf0, (void**)&g_orig_eaf0);
    int r8 = DobbyHook((void*)(base + SITE_D6E0), (void*)Hook_d6e0, (void**)&g_orig_d6e0);
    int r9 = DobbyHook((void*)(base + SITE_DAA0), (void*)Hook_daa0, (void**)&g_orig_daa0);
    int r10 = DobbyHook((void*)(base + SITE_C2E0), (void*)Hook_c2e0, (void**)&g_orig_c2e0);
    int r11 = DobbyHook((void*)(base + SITE_86DA0A), (void*)Hlsd86EntryA, &g_orig_86da0a);
    int r12 = DobbyHook((void*)(base + SITE_86DA0B), (void*)Hlsd86EntryB, &g_orig_86da0b);
    int r13 = DobbyHook((void*)(base + SITE_DF60), (void*)Hook_df60, (void**)&g_orig_df60);
    int r14 = DobbyHook((void*)(base + SITE_CD40), (void*)Hook_cd40, (void**)&g_orig_cd40);
    int r15 = DobbyHook((void*)(base + SITE_83560A), (void*)Hlsd83560EntryA, &g_orig_83560a);
    int r16 = DobbyHook((void*)(base + SITE_83560B), (void*)Hlsd83560EntryB, &g_orig_83560b);
    int r17 = DobbyHook((void*)(base + SITE_F120), (void*)Hook_f120, (void**)&g_orig_f120);
    __android_log_print(ANDROID_LOG_INFO, "Hlsd", "[Hlsd] tracking install rc=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", r0,r1,r2,r3,r4,r5,r6,r7,r8,r9,r10,r11,r12,r13,r14,r15,r16,r17);
}
static void sync(int part, int esp) {
    if (part < 0) part = 0; if (part > 5) part = 5;
    g_part.store(part); g_esp.store(esp != 0 ? 1 : 0);
    __android_log_print(ANDROID_LOG_INFO, "Hlsd", "[Hlsd] state part=%d esp=%d", part, esp != 0 ? 1 : 0);
}
} // namespace hlsd_track
#endif
