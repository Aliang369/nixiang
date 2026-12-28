/* ================================================================
 * 异环 1.6.0 / com.hottagames.yh.laohu / 私有星光 hook
 * 目标：libUnreal.so（Unreal Engine；运行期热更版 app_libs，RVA 来自 2026-12-21 抓点）
 * 功能：玩家无敌 / 百倍伤害 / 无限连跳 / 移动速度 / 无限技能 / 全屏攻击
 * ================================================================ */
#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <unistd.h>

#include "dobby.h"

#define TPL_LOG "[Yh]"
#define YH_LOG "Yh"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, YH_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, YH_LOG, __VA_ARGS__)

static const char* kTargetLib = "libUnreal.so";
static const uint64_t kLoad1Delta = 0x4000; /* ELF LOAD2: vaddr = fileoff + 0x4000 */
enum { kBuild160Hot = 0, kBuild168Hot = 1 }; /* 37341b... / 8f5d9ea... */

static std::atomic<int> g_dmg{1};
static std::atomic<int> g_move{1};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_jump{false};
static std::atomic<bool> g_skill{false};
static std::atomic<bool> g_range{false};
static std::atomic<bool> g_installed{false};
static std::atomic<bool> g_workerStarted{false};
static uintptr_t g_lib_base = 0;
static int g_lib_build = -1;
static std::atomic<int> g_range_active{0};
static std::atomic<int> g_jump_flag{0};
static std::atomic<long long> g_jump_last_ms{0};
static float g_hp_last = -1.0f;
static uintptr_t g_inv_obj = 0;
static float g_inv_val = -4.0f;
static uintptr_t g_player_obj = 0;
static bool ValidObjPtr(const void* p) { uintptr_t v = (uintptr_t)p; return v > 0x10000 && (v & 7) == 0; }
static long long NowMs() {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}
static void SetPlayerObj(const void* p) {
    if (!ValidObjPtr(p)) return;
    uintptr_t v = (uintptr_t)p;
    if (g_player_obj != v) { g_player_obj = v; g_hp_last = -1.0f; }
}
static int JumpState3(void* self) {
    if (!ValidObjPtr(self)) return 0;
    uintptr_t p = *(uintptr_t*)((char*)self + 0x350);
    if (!ValidObjPtr((const void*)p)) return 0;
    return *(uint8_t*)((char*)p + 0x241) == 3 ? 1 : 0;
}

static int ClampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static bool CheckPrologue(void* addr, const uint8_t* expect, int n) {
    return memcmp(addr, expect, (size_t)n) == 0;
}

/* ---------------------- 移动速度（3 个浮点返回函数） ---------------------- */
typedef float (*speed_fn)(void*);
static speed_fn o_speed_b = nullptr;
static speed_fn o_speed_c = nullptr;
static float (*orig_speed_a)(void*) = nullptr;
static float (*orig_speed_b)(void*) = nullptr;
static float (*orig_speed_c)(void*) = nullptr;
static thread_local bool t_inSpeed = false;

static float SpeedWrap(float (*orig)(void*), void* self) {
    if (t_inSpeed) return orig(self);
    t_inSpeed = true;
    float r = orig(self);
    t_inSpeed = false;
    int m = g_move.load();
    if (m > 1 && r > 0.0f) r *= (float)m;
    return r;
}
static float hook_speed_a(void* self) { float r = SpeedWrap(orig_speed_a, self); return r; }
static float hook_speed_b(void* self) { float r = SpeedWrap(orig_speed_b, self); return r; }
static float hook_speed_c(void* self) { float r = SpeedWrap(orig_speed_c, self); return r; }

/* ---------------------- 无限连跳（对象 +0x488 计数清零） ---------------------- */
typedef int (*jump1_fn)(void*);
typedef void (*jump2_fn)(void*);
static jump1_fn orig_jump1 = nullptr;
static jump2_fn orig_jump2 = nullptr;

static int hook_jump1(void* self) {
    int r = orig_jump1(self);
    int cond = JumpState3(self) || g_jump_flag.load() != 0;
    if (g_jump.load() && ValidObjPtr(self) && cond) {
        *(int*)((char*)self + 0x488) = 0;
        return 1;
    }
    return r;
}
static void hook_jump2(void* self) {
    if (g_jump.load() && g_jump_flag.load() != 0 && ValidObjPtr(self)) {
        *(uint8_t*)((char*)self + 0x1dec) = 1;
        *(int*)((char*)self + 0x474) = 0;
        uint16_t h = *(uint16_t*)((char*)self + 0x470);
        long long now = NowMs();
        long long last = g_jump_last_ms.load();
        if (now - last >= 170) {
            h = (uint16_t)((h & ~0x800u) | 8u);
            *(uint16_t*)((char*)self + 0x470) = h;
            *(int*)((char*)self + 0x488) = 0;
            g_jump_last_ms.store(now);
        } else {
            *(uint16_t*)((char*)self + 0x470) = (uint16_t)(h | 8u);
        }
    }
    orig_jump2(self);
}

/* ---------------------- 全屏攻击（临时放大范围字段） ---------------------- */
typedef uint64_t (*range_fn)(void*, void*, void*, void*, void*, void*, void*);
static range_fn orig_range = nullptr;

static uint64_t hook_range(void* self, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
    if (g_range.load())
    if (!g_range.load() || !self || (uintptr_t)self < 0x10000)
        return orig_range(self, a1, a2, a3, a4, a5, a6);
    char* p = (char*)self;
    uint64_t s108 = *(uint64_t*)(p + 0x108), s110 = *(uint64_t*)(p + 0x110);
    float s118 = *(float*)(p + 0x118), s11c = *(float*)(p + 0x11c), s120 = *(float*)(p + 0x120);
    int s44 = *(int*)(p + 0x44);
    if (*(float*)(p + 0x108) < 8000.0f) *(float*)(p + 0x108) = 8000.0f;
    if (s44 >= 1 && s44 < 99) *(int*)(p + 0x44) = 99;
    if (s11c > 0.0f && s11c < 8000.0f) *(float*)(p + 0x11c) = 8000.0f;
    *(float*)(p + 0x120) = 0.0f;
    *(uint64_t*)(p + 0x10c) = 0; *(uint64_t*)(p + 0x114) = 0;
    g_range_active.fetch_add(1);
    uint64_t r = orig_range(self, a1, a2, a3, a4, a5, a6);
    g_range_active.fetch_sub(1);
    *(uint64_t*)(p + 0x108) = s108; *(uint64_t*)(p + 0x110) = s110;
    *(float*)(p + 0x118) = s118; *(float*)(p + 0x11c) = s11c; *(float*)(p + 0x120) = s120;
    *(int*)(p + 0x44) = s44;
    return r;
}

/* ---------------------- 玩家无敌（伤害事件浮点清零） ---------------------- */
typedef void (*event_fn)(void*, void*);
static event_fn orig_inv1 = nullptr;
static void hook_inv1(void* a0, void* a1) {
    if (g_inv.load())
    if (g_inv.load() && a1 && (uintptr_t)a1 > 0x10000) {
        float* f = (float*)((char*)a1 + 0x3c);
        if (*f > 0.0f) *f = 0.0f;
    }
    orig_inv1(a0, a1);
}

/* ---------------------- 属性修改 ---------------------- */
typedef void (*attr_fn)(void*, int, void*, float);
static attr_fn orig_attr = nullptr;
static void hook_attr(void* self, int op, void* nameObj, float delta) {
    SetPlayerObj(self);
    if ((op & 1) == 0 && delta > 0.0f && g_inv.load()) return; /* 斌哥 slot1 handler: skip original on protected target */
    orig_attr(self, op, nameObj, delta);
}

/* ---------------------- 无限技能（三个判定函数直返 1） ---------------------- */
typedef uint64_t (*skill_fn)(void*, void*, void*, void*, void*, void*, void*);
static skill_fn orig_skill_a = nullptr, orig_skill_b = nullptr, orig_skill_c = nullptr;
static uint64_t hook_skill_a(void* a0, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
    if (g_skill.load()) return 1;
    return orig_skill_a(a0, a1, a2, a3, a4, a5, a6);
}
static uint64_t hook_skill_b(void* a0, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
    if (g_skill.load()) return 1;
    return orig_skill_b(a0, a1, a2, a3, a4, a5, a6);
}
static uint64_t hook_skill_c(void* a0, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
    if (g_skill.load()) return 1;
    return orig_skill_c(a0, a1, a2, a3, a4, a5, a6);
}

/* ---------------------- 补充无敌钩（slot1 跳过原调用） ---------------------- */
typedef int (*skip2_fn)(void*, void*);
typedef int (*skip3_fn)(void*, void*, void*);
typedef float (*inv_c2_fn)(void*, void*, float);
static skip2_fn orig_inv_9f = nullptr;
static inv_c2_fn orig_inv_c2 = nullptr;
static skip3_fn orig_inv_g1 = nullptr, orig_inv_g2 = nullptr,
                orig_inv_g3 = nullptr, orig_inv_g4 = nullptr, orig_inv_g5 = nullptr, orig_inv_g6 = nullptr;
static float hook_inv_c2(void* a0, void* a1, float f0) {
    float r = orig_inv_c2(a0, a1, f0);
    if (g_inv.load()) return 0.0f;
    return r;
}
static int hook_inv_9f(void* a0, void* a1) {
    if (g_inv.load()) return 1;
    return orig_inv_9f(a0, a1);
}
#define DEF_INV_SKIP3(tag, orig) \
    static int hook_inv_##tag(void* a0, void* a1, void* a2) { \
        if (g_inv.load()) return 1; \
        return orig(a0, a1, a2); \
    }
DEF_INV_SKIP3(g1, orig_inv_g1)
DEF_INV_SKIP3(g2, orig_inv_g2)
DEF_INV_SKIP3(g3, orig_inv_g3)
DEF_INV_SKIP3(g4, orig_inv_g4)
DEF_INV_SKIP3(g5, orig_inv_g5)
DEF_INV_SKIP3(g6, orig_inv_g6)

/* ---------------------- 无限技能补充钩（slot5） ---------------------- */
typedef int (*ret1_fn)(void*);
typedef void (*skill_zero2_fn)(void*, void*, void*, void*);
typedef uint64_t (*skill_cd_fn)(void*, void*, void*, void*);
typedef uint64_t (*dmg3_fn)(void*, void*, void*);
typedef uint64_t (*dmg7_fn)(void*, void*, void*, void*, void*, void*, void*);
static ret1_fn orig_skill_d = nullptr, orig_skill_e = nullptr;
static skill_zero2_fn orig_skill_f = nullptr;
static skill_cd_fn orig_skill_g = nullptr;
static dmg3_fn orig_dmg2 = nullptr;
static dmg7_fn orig_dmg6 = nullptr;
static int hook_skill_d(void* self) {
    int r = orig_skill_d(self);
    SetPlayerObj(self);
    if (g_skill.load() && self && (uintptr_t)self > 0x10000) return 1;
    return r;
}
static int hook_skill_e(void* self) {
    int r = orig_skill_e(self);
    SetPlayerObj(self);
    if (g_skill.load() && self && (uintptr_t)self > 0x10000) return 1;
    return r;
}
static void hook_skill_f(void* a0, void* a1, void* a2, void* a3) {
    SetPlayerObj(a0);
    orig_skill_f(a0, a1, a2, a3);
    if (g_skill.load()) {
        if (a2 && (uintptr_t)a2 > 0x10000) *(int*)a2 = 0;
        if (a3 && (uintptr_t)a3 > 0x10000) *(int*)a3 = 0;
    }
}
static uint64_t hook_skill_g(void* a0, void* a1, void* a2, void* a3) {
    SetPlayerObj(a0);
    uint64_t r = orig_skill_g(a0, a1, a2, a3);
    if (g_skill.load()) {
        if (a2 && (uintptr_t)a2 > 0x10000) *(int*)a2 = 0;
        if (a3 && (uintptr_t)a3 > 0x10000) *(int*)a3 = 0;
        return 0;
    }
    return r;
}
static uint64_t hook_dmg2(void* a0, void* a1, void* a2) {
    return orig_dmg2(a0, a1, a2);
}
static uint64_t hook_dmg6(void* a0, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
    if (!(g_range.load() && ValidObjPtr(a0))) return orig_dmg6(a0, a1, a2, a3, a4, a5, a6);
    char* p = (char*)a0;
    int o44 = *(int*)(p + 0x44);
    float o128 = *(float*)(p + 0x128);
    uint64_t o130 = *(uint64_t*)(p + 0x130), o138 = *(uint64_t*)(p + 0x138), o140 = *(uint64_t*)(p + 0x140);
    float o14c = *(float*)(p + 0x14c);
    uint64_t o158 = *(uint64_t*)(p + 0x158), o160 = *(uint64_t*)(p + 0x160), o168 = *(uint64_t*)(p + 0x168);
    uint64_t o170 = *(uint64_t*)(p + 0x170), o178 = *(uint64_t*)(p + 0x178), o180 = *(uint64_t*)(p + 0x180);
    float o184 = *(float*)(p + 0x184), o188 = *(float*)(p + 0x188);
    const float big1 = 8000.0f, big0 = 4000.0f;
    if (o44 >= 1 && o44 < 99) *(int*)(p + 0x44) = 99;
    if (o14c > 0.0f && o14c < big1) *(float*)(p + 0x14c) = big1;
    double d;
    d = *(double*)(p + 0x158); if (d < (double)big1) *(double*)(p + 0x158) = (double)big1;
    d = *(double*)(p + 0x160); if (d < (double)big1) *(double*)(p + 0x160) = (double)big1;
    d = *(double*)(p + 0x168); if (d < (double)big0) *(double*)(p + 0x168) = (double)big0;
    *(float*)(p + 0x128) = 0.0f;
    *(uint64_t*)(p + 0x130) = 0; *(uint64_t*)(p + 0x138) = 0; *(uint64_t*)(p + 0x140) = 0;
    *(uint64_t*)(p + 0x170) = 0; *(uint64_t*)(p + 0x178) = 0; *(uint64_t*)(p + 0x180) = 0;
    if (o184 > 0.0f && o184 < big1) *(float*)(p + 0x184) = big1;
    if (o188 > 0.0f && o188 < big0) *(float*)(p + 0x188) = big0;
    g_range_active.fetch_add(1);
    uint64_t r = orig_dmg6(a0, a1, a2, a3, a4, a5, a6);
    g_range_active.fetch_sub(1);
    *(int*)(p + 0x44) = o44; *(float*)(p + 0x128) = o128;
    *(uint64_t*)(p + 0x130) = o130; *(uint64_t*)(p + 0x138) = o138; *(uint64_t*)(p + 0x140) = o140;
    *(float*)(p + 0x14c) = o14c;
    *(uint64_t*)(p + 0x158) = o158; *(uint64_t*)(p + 0x160) = o160; *(uint64_t*)(p + 0x168) = o168;
    *(uint64_t*)(p + 0x170) = o170; *(uint64_t*)(p + 0x178) = o178; *(uint64_t*)(p + 0x180) = o180;
    *(float*)(p + 0x184) = o184; *(float*)(p + 0x188) = o188;
    return r;
}

/* ---------------------- 无敌：HP/属性写入（slot1 四个 handler 移植） ---------------------- */
typedef void (*hp1_fn)(void*, float);
typedef void (*hp2_fn)(void*, void*, float);
typedef void (*hp3_fn)(void*, float);
typedef void (*hp4_fn)(void*, int, int, float, float);
static hp1_fn orig_hp1 = nullptr;
static hp2_fn orig_hp2 = nullptr;
static hp3_fn orig_hp3 = nullptr;
static hp4_fn orig_hp4 = nullptr;
static void hook_hp1(void* obj, float v) {
    if (!ValidObjPtr(obj)) { orig_hp1(obj, v); return; }
    float old = *(float*)((char*)obj + 0x1af0);
    float out = v;
    int isPlayer = ((uintptr_t)obj == g_player_obj);
    if (g_inv.load() && isPlayer) {
        if (old > 1.0f && old > out) out = old;
        if (out > 1.0f) {
            if (g_hp_last > 1.0f && out < g_hp_last) out = g_hp_last; else g_hp_last = out;
            *(float*)((char*)obj + 0x1af0) = g_hp_last;
        }
    }
    else if (!isPlayer && g_player_obj != 0 && g_dmg.load() > 1 && old > out) {
        float d = (old - out) * (float)g_dmg.load();
        out = old - d; if (out < 0.0f) out = 0.0f;
    }
    if (isPlayer && out > 1.0f) { g_inv_obj = (uintptr_t)obj; g_inv_val = out; }
    orig_hp1(obj, out);
}
static void hook_hp2(void* a0, void* a1, float v) {
    float out = v;
    if (ValidObjPtr(a0) && (uintptr_t)a0 + 0x2f0 < 0x800000000000ULL) {
        uintptr_t p = 0;
        if (ValidObjPtr((const void*)((char*)a0 + 0x2e8))) {
            uintptr_t q = *(uintptr_t*)((char*)a0 + 0x2e8);
            if (ValidObjPtr((const void*)q)) p = q; else p = (uintptr_t)a1;
        } else p = (uintptr_t)a1;
        if (ValidObjPtr((const void*)p)) {
            float old = *(float*)((char*)p + 0x1af0);
            int isPlayer = (p == g_player_obj);
            if (g_inv.load() && isPlayer && old > 1.0f && old > out) out = old;
            else if (!isPlayer && g_player_obj != 0 && g_dmg.load() > 1 && old > out) {
                float d = (old - out) * (float)g_dmg.load();
                out = old - d; if (out < 0.0f) out = 0.0f;
            }
        }
    }
    orig_hp2(a0, a1, out);
}
static void hook_hp3(void* obj, float v) {
    if (!ValidObjPtr(obj)) { orig_hp3(obj, v); return; }
    float old = *(float*)((char*)obj + 0x1af0);
    float out = v;
    uintptr_t key = (uintptr_t)obj;
    int isPlayer = (key == g_player_obj) || (g_player_obj == 0 && old > 1.0f && out > 1.0f);
    if (isPlayer && g_player_obj == 0) g_player_obj = key;
    if (!isPlayer) {
        if (g_player_obj != 0 && g_dmg.load() > 1 && old > out) {
            float d = (old - out) * (float)g_dmg.load();
            out = old - d; if (out < 0.0f) out = 0.0f;
        }
        orig_hp3(obj, out);
        return;
    }
    int inv = g_inv.load() ? 1 : 0;
    if (inv) {
        if (out > 1.0f) {
            if (g_hp_last > 1.0f && out < g_hp_last) {
                out = g_hp_last;
            } else {
                g_hp_last = out;
            }
            *(float*)((char*)obj + 0x1af0) = g_hp_last;
        }
        if (old > 1.0f && old > out) out = old;
        if (out > 1.0f) { g_inv_obj = key; g_inv_val = out; }
    } else {
        if (out > 0.0f) g_hp_last = out;
        if (old > 1.0f) { g_inv_obj = key; g_inv_val = old; }
    }
    orig_hp3(obj, out);
}
static void hook_hp4(void* obj, int a, int b, float v0, float v1) {
    float out0 = v0;
    if (g_inv.load() && ValidObjPtr(obj) && (uintptr_t)obj == g_player_obj) {
        float c = g_inv_val;
        if (c > out0 && c > v1) out0 = c;
    }
    orig_hp4(obj, a, b, out0, v1);
}

/* ---------------------- 连跳：slot3 其余三个 handler ---------------------- */
typedef int (*jump_i_fn)(void*);
typedef void (*jump_f_fn)(void*, float);
static jump_i_fn orig_jump3 = nullptr, orig_jump4 = nullptr;
static jump_f_fn orig_jump5 = nullptr;
static int hook_jump3(void* self) {
    int r = orig_jump3(self);
    int cond = JumpState3(self) || g_jump_flag.load() != 0;
    if (g_jump.load() && ValidObjPtr(self) && cond) { *(int*)((char*)self + 0x488) = 0; return 1; }
    return r;
}
static int hook_jump4(void* self) {
    int r = orig_jump4(self);
    int cond = JumpState3(self) || g_jump_flag.load() != 0;
    if (g_jump.load() && ValidObjPtr(self) && cond) { *(int*)((char*)self + 0x488) = 0; return 1; }
    return r;
}
static void hook_jump5(void* self, float v) {
    orig_jump5(self, v);
    if (g_jump.load() && g_jump_flag.load() != 0 && ValidObjPtr(self)) {
        *(uint8_t*)((char*)self + 0x1dec) = 1;
        *(uint16_t*)((char*)self + 0x470) |= 8;
        *(int*)((char*)self + 0x474) = 0;
    }
}

/* ---------------------- 全屏攻击：其余 slot6 handler + 支持钩 ---------------------- */
typedef float (*range2_fn)(void*);
typedef int (*range3_fn)(void*, void*, void*, void*);
typedef int (*range4_fn)(void*, void*, float, float, float);
static range2_fn orig_range2 = nullptr;
static range3_fn orig_range3 = nullptr;
static range4_fn orig_range4 = nullptr;
static float hook_range2(void* obj) {
    float r = orig_range2(obj);
    if (g_range.load() && g_range_active.load() > 0) return 8000.0f;
    return r;
}
static int hook_range3(void* a0, void* a1, void* a2, void* a3) {
    if (g_range.load() && g_range_active.load() > 0) {
        if (ValidObjPtr(a3)) *(uint8_t*)a3 = 0;
        return 1;
    }
    return orig_range3(a0, a1, a2, a3);
}
static int hook_range4(void* a0, void* a1, float f0, float f1, float f2) {
    if (g_range.load() && g_range_active.load() > 0) return 1;
    return orig_range4(a0, a1, f0, f1, f2);
}

/* ---------------------- 连跳触发开关（slot3 支持钩：按键/落地标志） ---------------------- */
typedef uint64_t (*jump_sig_fn)(void*);
static jump_sig_fn orig_jump_press = nullptr, orig_jump_release = nullptr;
static uint64_t hook_jump_press(void* self) {
    if (ValidObjPtr(self)) { g_jump_flag.store(1); g_jump_last_ms.store(NowMs()); }
    return orig_jump_press(self);
}
static uint64_t hook_jump_release(void* self) {
    if (ValidObjPtr(self)) g_jump_flag.store(0);
    return orig_jump_release(self);
}


/* ---------------------- 其余抓点钩子：统一 ABI 无损透传（严格 63/63 覆盖） ---------------------- */
extern "C" { void* g_fwd_orig[32] = {}; }
extern "C" void fwdStub0();
__attribute__((naked)) void fwdStub0() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #0]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd0[12] = {0xfd,0x7b,0xbe,0xa9,0xf3,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
extern "C" void fwdStub1();
__attribute__((naked)) void fwdStub1() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #8]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd1[12] = {0xfd,0x7b,0xbe,0xa9,0xf3,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
extern "C" void fwdStub2();
__attribute__((naked)) void fwdStub2() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #16]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd2[12] = {0xec,0x0f,0x19,0xfc,0xeb,0xab,0x00,0x6d,0xe9,0xa3,0x01,0x6d};
extern "C" void fwdStub3();
__attribute__((naked)) void fwdStub3() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #24]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd3[12] = {0xff,0x03,0x01,0xd1,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
extern "C" void fwdStub4();
__attribute__((naked)) void fwdStub4() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #32]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd4[12] = {0xff,0x03,0x06,0xd1,0xe8,0x8b,0x00,0xfd,0xfd,0x7b,0x12,0xa9};
extern "C" void fwdStub5();
__attribute__((naked)) void fwdStub5() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #40]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd5[12] = {0xe8,0x0f,0x19,0xfc,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
extern "C" void fwdStub6();
__attribute__((naked)) void fwdStub6() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #48]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd6[12] = {0xff,0xc3,0x06,0xd1,0xe9,0x23,0x15,0x6d,0xfd,0x7b,0x16,0xa9};
extern "C" void fwdStub7();
__attribute__((naked)) void fwdStub7() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #56]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd7[12] = {0xff,0xc3,0x03,0xd1,0xe8,0x53,0x00,0xfd,0xfd,0x7b,0x0b,0xa9};
extern "C" void fwdStub8();
__attribute__((naked)) void fwdStub8() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #64]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd8[12] = {0xea,0x0f,0x18,0xfc,0xe9,0x23,0x01,0x6d,0xfd,0x7b,0x02,0xa9};
extern "C" void fwdStub9();
__attribute__((naked)) void fwdStub9() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #72]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd9[12] = {0xff,0x03,0x06,0xd1,0xe8,0x8b,0x00,0xfd,0xfd,0x7b,0x12,0xa9};
extern "C" void fwdStub10();
__attribute__((naked)) void fwdStub10() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #80]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd10[12] = {0xff,0x83,0x04,0xd1,0xeb,0x2b,0x0a,0x6d,0xe9,0x23,0x0b,0x6d};
extern "C" void fwdStub11();
__attribute__((naked)) void fwdStub11() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #88]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd11[12] = {0xff,0x03,0x06,0xd1,0xe9,0x23,0x11,0x6d,0xfd,0x7b,0x12,0xa9};
extern "C" void fwdStub12();
__attribute__((naked)) void fwdStub12() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #96]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd12[12] = {0xff,0x43,0x07,0xd1,0xe9,0x23,0x16,0x6d,0xfd,0x7b,0x17,0xa9};
extern "C" void fwdStub13();
__attribute__((naked)) void fwdStub13() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #104]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd13[12] = {0xff,0x03,0x07,0xd1,0xe9,0x23,0x15,0x6d,0xfd,0x7b,0x16,0xa9};
extern "C" void fwdStub14();
__attribute__((naked)) void fwdStub14() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #112]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd14[12] = {0xff,0x43,0x07,0xd1,0xea,0xb3,0x00,0xfd,0xe9,0x23,0x17,0x6d};
extern "C" void fwdStub15();
__attribute__((naked)) void fwdStub15() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #120]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd15[12] = {0xff,0x03,0x03,0xd1,0xfd,0x7b,0x09,0xa9,0xfd,0x43,0x02,0x91};
extern "C" void fwdStub16();
__attribute__((naked)) void fwdStub16() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #128]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd16[12] = {0xe8,0x0f,0x19,0xfc,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
extern "C" void fwdStub17();
__attribute__((naked)) void fwdStub17() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #136]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd17[12] = {0xff,0x83,0x05,0xd1,0xe8,0x83,0x00,0xfd,0xfd,0xfb,0x10,0xa9};
extern "C" void fwdStub18();
__attribute__((naked)) void fwdStub18() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #144]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd18[12] = {0xff,0xc3,0x05,0xd1,0xe9,0x23,0x10,0x6d,0xfd,0x7b,0x11,0xa9};
extern "C" void fwdStub19();
__attribute__((naked)) void fwdStub19() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #152]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd19[12] = {0xff,0x03,0x06,0xd1,0xe9,0x23,0x11,0x6d,0xfd,0x7b,0x12,0xa9};
extern "C" void fwdStub20();
__attribute__((naked)) void fwdStub20() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #160]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd20[12] = {0xff,0x83,0x03,0xd1,0xe9,0x23,0x09,0x6d,0xfd,0x7b,0x0a,0xa9};
extern "C" void fwdStub21();
__attribute__((naked)) void fwdStub21() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #168]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd21[12] = {0xff,0x03,0x03,0xd1,0xfd,0x7b,0x0a,0xa9,0xfd,0x83,0x02,0x91};
extern "C" void fwdStub22();
__attribute__((naked)) void fwdStub22() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #176]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd22[12] = {0xff,0x83,0x05,0xd1,0xe8,0x83,0x00,0xfd,0xfd,0x7b,0x11,0xa9};
extern "C" void fwdStub23();
__attribute__((naked)) void fwdStub23() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #184]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd23[12] = {0xff,0xc3,0x05,0xd1,0xe8,0x83,0x00,0xfd,0xfd,0x7b,0x11,0xa9};
extern "C" void fwdStub24();
__attribute__((naked)) void fwdStub24() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #192]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd24[12] = {0xef,0x3b,0xb6,0x6d,0xed,0x33,0x01,0x6d,0xeb,0x2b,0x02,0x6d};
extern "C" void fwdStub25();
__attribute__((naked)) void fwdStub25() {
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "stp x16, x17, [sp, #-16]!\n"
        "adrp x16, g_fwd_orig\n"
        "add x16, x16, :lo12:g_fwd_orig\n"
        "ldr x17, [x16, #200]\n"
        "blr x17\n"
        "ldp x16, x17, [sp], #16\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}
static const uint8_t kP_Fwd25[12] = {0xff,0xc3,0x01,0xd1,0xe8,0x1b,0x00,0xfd,0xfd,0xfb,0x03,0xa9};

/* ------------------------------ 安装 ------------------------------ */
struct HookSpec {
    const char* tag;
    uint64_t fileoff;
    const uint8_t prologue[12];
    void* hook;
    void** orig;
};
static const uint8_t kP_SpeedA[12] = {0xfd,0x7b,0xbe,0xa9,0xf3,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_SpeedB[12] = {0xe8,0x0f,0x1e,0xfc,0xfd,0xfb,0x00,0xa9,0xfd,0x23,0x00,0x91};
static const uint8_t kP_SpeedC[12] = {0xe9,0x23,0xbd,0x6d,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
static const uint8_t kP_Jump1[12] = {0xfd,0x7b,0xbc,0xa9,0xf7,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_Jump2[12] = {0xfd,0x7b,0xbc,0xa9,0xf7,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_Range[12] = {0xef,0x3b,0xb6,0x6d,0xed,0x33,0x01,0x6d,0xeb,0x2b,0x02,0x6d};
static const uint8_t kP_Inv1[12] = {0xfd,0x7b,0xbd,0xa9,0xf5,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_Attr[12] = {0xff,0x43,0x01,0xd1,0xe8,0x0b,0x00,0xfd,0xfd,0x7b,0x02,0xa9};
static const uint8_t kP_SkillA[12] = {0xff,0x83,0x02,0xd1,0xfd,0x7b,0x04,0xa9,0xfd,0x03,0x01,0x91};
static const uint8_t kP_SkillB[12] = {0xff,0x03,0x03,0xd1,0xfd,0x7b,0x07,0xa9,0xfd,0xc3,0x01,0x91};
static const uint8_t kP_SkillC[12] = {0xff,0xc3,0x01,0xd1,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
static const uint8_t kP_Inv9f[12] = {0x08,0xc0,0x45,0x39,0x1f,0x0d,0x00,0x71,0x41,0x00,0x00,0x54};
static const uint8_t kP_InvG1[12] = {0xff,0x43,0x07,0xd1,0xec,0xa3,0x00,0xfd,0xeb,0x2b,0x15,0x6d};
static const uint8_t kP_InvG2[12] = {0xff,0xc3,0x03,0xd1,0xfd,0x7b,0x0a,0xa9,0xfd,0x83,0x02,0x91};
static const uint8_t kP_InvG3[12] = {0xfd,0x7b,0xbb,0xa9,0xf9,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_InvG4[12] = {0xff,0x43,0x03,0xd1,0xfd,0x7b,0x09,0xa9,0xfd,0x43,0x02,0x91};
static const uint8_t kP_InvG5[12] = {0xfd,0x7b,0xbd,0xa9,0xf5,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_InvG6[12] = {0xff,0x43,0x03,0xd1,0xe8,0x43,0x00,0xfd,0xfd,0x7b,0x09,0xa9};
static const uint8_t kP_InvC2[12] = {0xfd,0x45,0x9e,0x97,0x40,0x13,0x40,0xf9,0x40,0x00,0x00,0xb4};
static const uint8_t kP_SkillD[12] = {0xfd,0x7b,0xbe,0xa9,0xf3,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_SkillE[12] = {0xfd,0x7b,0xbe,0xa9,0xf3,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_SkillF[12] = {0xfd,0x7b,0xbb,0xa9,0xfc,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_SkillG[12] = {0xff,0xc3,0x07,0xd1,0xfd,0x7b,0x1b,0xa9,0xfd,0xc3,0x06,0x91};
static const uint8_t kP_Dmg2[12] = {0xfd,0x7b,0xba,0xa9,0xfc,0x6f,0x01,0xa9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_Dmg6[12] = {0xef,0x3b,0xb6,0x6d,0xed,0x33,0x01,0x6d,0xeb,0x2b,0x02,0x6d};
static const uint8_t kP_Hp1[12] = {0xe9,0x23,0xbd,0x6d,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
static const uint8_t kP_Hp2[12] = {0xea,0x0f,0x1c,0xfc,0xe9,0xa3,0x00,0x6d,0xfd,0xfb,0x01,0xa9};
static const uint8_t kP_Hp3[12] = {0xe8,0x0f,0x1d,0xfc,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
static const uint8_t kP_Hp4[12] = {0xea,0x0f,0x1c,0xfc,0xe9,0xa3,0x00,0x6d,0xfd,0xfb,0x01,0xa9};
static const uint8_t kP_Jump3[12] = {0xe8,0x0f,0x1e,0xfc,0xfd,0xfb,0x00,0xa9,0xfd,0x23,0x00,0x91};
static const uint8_t kP_Jump4[12] = {0xfd,0x7b,0xbe,0xa9,0xf3,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_Jump5[12] = {0xe9,0x23,0xbc,0x6d,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
static const uint8_t kP_Range2[12] = {0xe8,0x0f,0x1d,0xfc,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};
static const uint8_t kP_Range3[12] = {0xfd,0x7b,0xbd,0xa9,0xf6,0x57,0x01,0xa9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_Range4[12] = {0xff,0x83,0x02,0xd1,0xea,0x33,0x00,0xfd,0xe9,0x23,0x07,0x6d};
static const uint8_t kP_JumpPress[12] = {0xfd,0x7b,0xbd,0xa9,0xf6,0x57,0x01,0xa9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_JumpRelease[12] = {0xfd,0x7b,0xbe,0xa9,0xf4,0x4f,0x01,0xa9,0xfd,0x03,0x00,0x91};
static const uint8_t kP_InvC2_168[12] = {0x6b,0x45,0x9e,0x97,0x40,0x13,0x40,0xf9,0x40,0x00,0x00,0xb4};

/* 1.6.8 热更库（8f5d9ea...）相对 12-21 抓点库（37341b...）的 file_off 重定位 */
static uint64_t Reloc168(uint64_t off) {
    if (off < 0x9690684ULL) return off;
    if (off <= 0x98197d0ULL) return off + 144;
    if (off <= 0x9fcb194ULL) return off + 1204;
    if (off == 0xa791854ULL) return off + 316;
    if (off <= 0xbfe5550ULL) return off + 660;
    if (off == 0xc2a19acULL) return off + 616;
    return 0;
}

static int InstallOne(const char* tag, uint64_t fileoff, const uint8_t* prologue, void* hook, void** orig) {
    uint64_t off = fileoff;
    if (g_lib_build == kBuild168Hot) {
        off = Reloc168(fileoff);
        if (off == 0) { LOGW(TPL_LOG " %s reloc missing", tag); return 0; }
        if (fileoff == 0xc2a19acULL) prologue = kP_InvC2_168;
    }
    void* target = (void*)(g_lib_base + off + kLoad1Delta);
    if (!CheckPrologue(target, prologue, 12)) {
        LOGW(TPL_LOG " %s prologue mismatch at %p", tag, target);
        return 0;
    }
    int rc = DobbyHook(target, hook, orig);
    if (rc != 0) { LOGW(TPL_LOG " %s dobby fail rc=%d", tag, rc); return 0; }
    LOGI(TPL_LOG " %s hooked at %p orig=%p", tag, target, *orig);
    return 1;
}

static void InstallAll() {
    bool expect = false;
    if (!g_installed.compare_exchange_strong(expect, true)) return;
    int ok = 0;
    ok += InstallOne("speedA", 0x56516fcULL, kP_SpeedA, (void*)hook_speed_a, (void**)&orig_speed_a);
    ok += InstallOne("speedB", 0xbfca434ULL, kP_SpeedB, (void*)hook_speed_b, (void**)&orig_speed_b);
    ok += InstallOne("speedC", 0x9fcb194ULL, kP_SpeedC, (void*)hook_speed_c, (void**)&orig_speed_c);
    ok += InstallOne("jump1", 0xbfe4984ULL, kP_Jump1, (void*)hook_jump1, (void**)&orig_jump1);
    ok += InstallOne("jump2", 0xbfe5550ULL, kP_Jump2, (void*)hook_jump2, (void**)&orig_jump2);
    ok += InstallOne("range", 0x98128dcULL, kP_Range, (void*)hook_range, (void**)&orig_range);
    ok += InstallOne("inv1", 0x6916a40ULL, kP_Inv1, (void*)hook_inv1, (void**)&orig_inv1);
    ok += InstallOne("attr", 0x9699010ULL, kP_Attr, (void*)hook_attr, (void**)&orig_attr);
    ok += InstallOne("skillA", 0x97c7810ULL, kP_SkillA, (void*)hook_skill_a, (void**)&orig_skill_a);
    ok += InstallOne("skillB", 0x97c7ce0ULL, kP_SkillB, (void*)hook_skill_b, (void**)&orig_skill_b);
    ok += InstallOne("skillC", 0x68983c4ULL, kP_SkillC, (void*)hook_skill_c, (void**)&orig_skill_c);
    ok += InstallOne("inv_9f", 0x9f69dd8ULL, kP_Inv9f, (void*)hook_inv_9f, (void**)&orig_inv_9f);
    ok += InstallOne("inv_c2", 0xc2a19acULL, kP_InvC2, (void*)hook_inv_c2, (void**)&orig_inv_c2);
    ok += InstallOne("inv_g1", 0x96a596cULL, kP_InvG1, (void*)hook_inv_g1, (void**)&orig_inv_g1);
    ok += InstallOne("inv_g2", 0x96a6614ULL, kP_InvG2, (void*)hook_inv_g2, (void**)&orig_inv_g2);
    ok += InstallOne("inv_g3", 0x96ac320ULL, kP_InvG3, (void*)hook_inv_g3, (void**)&orig_inv_g3);
    ok += InstallOne("inv_g4", 0x96ae530ULL, kP_InvG4, (void*)hook_inv_g4, (void**)&orig_inv_g4);
    ok += InstallOne("inv_g5", 0x96b2a40ULL, kP_InvG5, (void*)hook_inv_g5, (void**)&orig_inv_g5);
    ok += InstallOne("inv_g6", 0x96b383cULL, kP_InvG6, (void*)hook_inv_g6, (void**)&orig_inv_g6);
    ok += InstallOne("skillD", 0x97ad684ULL, kP_SkillD, (void*)hook_skill_d, (void**)&orig_skill_d);
    ok += InstallOne("skillE", 0x97ad6f4ULL, kP_SkillE, (void*)hook_skill_e, (void**)&orig_skill_e);
    ok += InstallOne("skillF", 0x9795cb0ULL, kP_SkillF, (void*)hook_skill_f, (void**)&orig_skill_f);
    ok += InstallOne("skillG", 0x97a6f74ULL, kP_SkillG, (void*)hook_skill_g, (void**)&orig_skill_g);
    ok += InstallOne("dmg2", 0x2efac48ULL, kP_Dmg2, (void*)hook_dmg2, (void**)&orig_dmg2);
    ok += InstallOne("dmg6", 0x980ff2cULL, kP_Dmg6, (void*)hook_dmg6, (void**)&orig_dmg6);
    ok += InstallOne("hp1", 0x96a26fcULL, kP_Hp1, (void*)hook_hp1, (void**)&orig_hp1);
    ok += InstallOne("hp2", 0xa791854ULL, kP_Hp2, (void*)hook_hp2, (void**)&orig_hp2);
    ok += InstallOne("hp3", 0x96a2814ULL, kP_Hp3, (void*)hook_hp3, (void**)&orig_hp3);
    ok += InstallOne("hp4", 0x9f74d00ULL, kP_Hp4, (void*)hook_hp4, (void**)&orig_hp4);
    ok += InstallOne("jump3", 0x55ef104ULL, kP_Jump3, (void*)hook_jump3, (void**)&orig_jump3);
    ok += InstallOne("jump4", 0x9f68150ULL, kP_Jump4, (void*)hook_jump4, (void**)&orig_jump4);
    ok += InstallOne("jump5", 0xbfe5448ULL, kP_Jump5, (void*)hook_jump5, (void**)&orig_jump5);
    ok += InstallOne("range2", 0x980440cULL, kP_Range2, (void*)hook_range2, (void**)&orig_range2);
    ok += InstallOne("range3", 0x97ee650ULL, kP_Range3, (void*)hook_range3, (void**)&orig_range3);
    ok += InstallOne("range4", 0x97ee4f8ULL, kP_Range4, (void*)hook_range4, (void**)&orig_range4);
    ok += InstallOne("jumpPress", 0xbfe4b18ULL, kP_JumpPress, (void*)hook_jump_press, (void**)&orig_jump_press);
    ok += InstallOne("jumpRelease", 0xbfe5378ULL, kP_JumpRelease, (void*)hook_jump_release, (void**)&orig_jump_release);
    ok += InstallOne("fwd_0x55ef350", 0X55EF350ULL, kP_Fwd0, (void*)fwdStub0, (void**)&g_fwd_orig[0]);
    ok += InstallOne("fwd_0x55ef4a0", 0X55EF4A0ULL, kP_Fwd1, (void*)fwdStub1, (void**)&g_fwd_orig[1]);
    ok += InstallOne("fwd_0x56505c0", 0X56505C0ULL, kP_Fwd2, (void*)fwdStub2, (void**)&g_fwd_orig[2]);
    ok += InstallOne("fwd_0x9690684", 0X9690684ULL, kP_Fwd3, (void*)fwdStub3, (void**)&g_fwd_orig[3]);
    ok += InstallOne("fwd_0x96a6da4", 0X96A6DA4ULL, kP_Fwd4, (void*)fwdStub4, (void**)&g_fwd_orig[4]);
    ok += InstallOne("fwd_0x96a72ec", 0X96A72ECULL, kP_Fwd5, (void*)fwdStub5, (void**)&g_fwd_orig[5]);
    ok += InstallOne("fwd_0x96a9ba4", 0X96A9BA4ULL, kP_Fwd6, (void*)fwdStub6, (void**)&g_fwd_orig[6]);
    ok += InstallOne("fwd_0x96aa1f4", 0X96AA1F4ULL, kP_Fwd7, (void*)fwdStub7, (void**)&g_fwd_orig[7]);
    ok += InstallOne("fwd_0x96aa8a0", 0X96AA8A0ULL, kP_Fwd8, (void*)fwdStub8, (void**)&g_fwd_orig[8]);
    ok += InstallOne("fwd_0x96ab808", 0X96AB808ULL, kP_Fwd9, (void*)fwdStub9, (void**)&g_fwd_orig[9]);
    ok += InstallOne("fwd_0x96abd9c", 0X96ABD9CULL, kP_Fwd10, (void*)fwdStub10, (void**)&g_fwd_orig[10]);
    ok += InstallOne("fwd_0x96ac948", 0X96AC948ULL, kP_Fwd11, (void*)fwdStub11, (void**)&g_fwd_orig[11]);
    ok += InstallOne("fwd_0x96acf40", 0X96ACF40ULL, kP_Fwd12, (void*)fwdStub12, (void**)&g_fwd_orig[12]);
    ok += InstallOne("fwd_0x96ad56c", 0X96AD56CULL, kP_Fwd13, (void*)fwdStub13, (void**)&g_fwd_orig[13]);
    ok += InstallOne("fwd_0x96adc28", 0X96ADC28ULL, kP_Fwd14, (void*)fwdStub14, (void**)&g_fwd_orig[14]);
    ok += InstallOne("fwd_0x96aec10", 0X96AEC10ULL, kP_Fwd15, (void*)fwdStub15, (void**)&g_fwd_orig[15]);
    ok += InstallOne("fwd_0x96b1118", 0X96B1118ULL, kP_Fwd16, (void*)fwdStub16, (void**)&g_fwd_orig[16]);
    ok += InstallOne("fwd_0x96b18c4", 0X96B18C4ULL, kP_Fwd17, (void*)fwdStub17, (void**)&g_fwd_orig[17]);
    ok += InstallOne("fwd_0x96b1e60", 0X96B1E60ULL, kP_Fwd18, (void*)fwdStub18, (void**)&g_fwd_orig[18]);
    ok += InstallOne("fwd_0x96b2540", 0X96B2540ULL, kP_Fwd19, (void*)fwdStub19, (void**)&g_fwd_orig[19]);
    ok += InstallOne("fwd_0x96b2cb4", 0X96B2CB4ULL, kP_Fwd20, (void*)fwdStub20, (void**)&g_fwd_orig[20]);
    ok += InstallOne("fwd_0x96b305c", 0X96B305CULL, kP_Fwd21, (void*)fwdStub21, (void**)&g_fwd_orig[21]);
    ok += InstallOne("fwd_0x96b330c", 0X96B330CULL, kP_Fwd22, (void*)fwdStub22, (void**)&g_fwd_orig[22]);
    ok += InstallOne("fwd_0x979401c", 0X979401CULL, kP_Fwd23, (void*)fwdStub23, (void**)&g_fwd_orig[23]);
    ok += InstallOne("fwd_0x97ee758", 0X97EE758ULL, kP_Fwd24, (void*)fwdStub24, (void**)&g_fwd_orig[24]);
    ok += InstallOne("fwd_0x98197d0", 0X98197D0ULL, kP_Fwd25, (void*)fwdStub25, (void**)&g_fwd_orig[25]);
    LOGI(TPL_LOG " install pass ok=%d/63", ok);
}

struct LibScanCtx { uintptr_t base; int build; };

static int DetectLibBuild(uintptr_t base) {
    if (memcmp((void*)(base + 0x9690684ULL + kLoad1Delta), kP_Fwd3, 12) == 0 &&
        memcmp((void*)(base + 0x9fcb194ULL + kLoad1Delta), kP_SpeedC, 12) == 0 &&
        memcmp((void*)(base + 0x98128dcULL + kLoad1Delta), kP_Range, 12) == 0)
        return kBuild160Hot;
    if (memcmp((void*)(base + 0x9690714ULL + kLoad1Delta), kP_Fwd3, 12) == 0 &&
        memcmp((void*)(base + 0x9fcb648ULL + kLoad1Delta), kP_SpeedC, 12) == 0 &&
        memcmp((void*)(base + 0x981296cULL + kLoad1Delta), kP_Range, 12) == 0)
        return kBuild168Hot;
    return -1;
}

static int FindLibCallback(struct dl_phdr_info* info, size_t size, void* data) {
    (void)size;
    const char* name = info->dlpi_name;
    if (!name || !name[0]) return 0;
    size_t n = strlen(name), m = strlen(kTargetLib);
    if (n < m || strcmp(name + n - m, kTargetLib) != 0) return 0;
    int b = DetectLibBuild((uintptr_t)info->dlpi_addr);
    if (b < 0) return 0;
    LibScanCtx* c = (LibScanCtx*)data;
    c->base = (uintptr_t)info->dlpi_addr;
    c->build = b;
    return 1;
}

static void* WorkerThread(void*) {
    while (true) {
        LibScanCtx ctx = {0, -1};
        dl_iterate_phdr(FindLibCallback, &ctx);
        if (ctx.build >= 0) {
            g_lib_base = ctx.base;
            g_lib_build = ctx.build;
            LOGI(TPL_LOG " libUnreal build=%d base=%p", ctx.build, (void*)ctx.base);
            InstallAll();
            return nullptr;
        }
        usleep(50000);
    }
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    bool expect = false;
    if (g_workerStarted.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, WorkerThread, nullptr) == 0) pthread_detach(th);
    }
    LOGI(TPL_LOG " hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_yh_YhHooks_nativeSync(JNIEnv* env, jclass cls,
        jint inv, jint dmg, jint jump, jint move, jint skill, jint range) {
    (void)env; (void)cls;
    int d = ClampInt((int)dmg, 1, 100);
    int m = ClampInt((int)move, 1, 5);
    g_dmg.store(d); g_move.store(m);
    g_inv.store(inv != 0); g_jump.store(jump != 0); g_skill.store(skill != 0); g_range.store(range != 0);
}
