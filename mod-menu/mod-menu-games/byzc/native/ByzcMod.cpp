#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <unistd.h>
#include "dobby.h"

#define BYZC_TAG "Byzc"
#define BYZC_LOGI(...) __android_log_print(ANDROID_LOG_INFO, BYZC_TAG, __VA_ARGS__)
#define BYZC_LOGW(...) __android_log_print(ANDROID_LOG_WARN, BYZC_TAG, __VA_ARGS__)

static const char* kLib = "libUnreal.so";
static uintptr_t g_base = 0;

/* WBQuartz ctx constants observed for this build (no cross-version reuse). */
static const int kMode158 = 6;      /* ctx+0x158 */
static const int kMode15c = 2;      /* ctx+0x15c */
static const int kJumpInit = 16;    /* ctx+0x154 */
static const int kMaxDamage = 100;  /* ctx+0x18 */
static const int kMaxSpeed = 5;     /* ctx+0x1c */

static std::atomic<int> g_inv{0};
static std::atomic<int> g_dmg{1};
static std::atomic<int> g_skill{0};
static std::atomic<int> g_speed{1};
static std::atomic<int> g_jump{0};
static std::atomic<void*> g_player{nullptr};       /* ctx+0x8 */
static std::atomic<void*> g_skillObj{nullptr};     /* ctx+0x1d8 */
static std::atomic<bool> g_speedWritten{false};    /* ctx+0x148 */
static std::atomic<int> g_stateCounter{0};         /* 0x400021004678 */
static std::atomic<int> g_predCounter{0};          /* 0x400021004698 */
static std::atomic<bool> g_jumpArmed{false};       /* ctx+0x149 */
static std::atomic<bool> g_jumpFlag14a{false};     /* ctx+0x14a */
static std::atomic<int> g_jumpCount{0};            /* ctx+0x14c */
static std::atomic<int> g_jumpFlag150{0};          /* ctx+0x150 */
static std::atomic<bool> g_jumpSuppress{false};    /* ctx+0x1e0 */
static thread_local int t_speedDepth = 0;

typedef void* (*WeakGetFn)(void*);
static WeakGetFn g_weakGet = nullptr;             /* libUnreal+0x575204c */
static void* (*g_getObjA)(void*) = nullptr;        /* libUnreal+0x8bf23bc (ctx+0x50) */
static int (*g_pred58)(void*) = nullptr;           /* libUnreal+0x80c5310 (ctx+0x58) */
static void* (*g_resolveOwner)(void*) = nullptr;   /* libUnreal+0x7ab83e8 (ctx+0x168) */
static void* (*g_resolveSub)(void*) = nullptr;     /* libUnreal+0x8bf748c (ctx+0x170) */

static inline bool Plausible(const void* p) {
    uintptr_t v = (uintptr_t)p;
    if (!v || (v & 7ULL) != 0) return false;
    v &= 0x00FFFFFFFFFFFFFFULL;
    if (v < 0x1000000000ULL) return false;
    return ((v - 0x1000000000ULL) >> 36) <= 0x7FEULL;
}

static inline bool IsPlayerObj(void* o) {
    if (!Plausible(o)) return false;
    void* c = g_player.load(std::memory_order_acquire);
    if (!c) return false;
    if (o == c) return true;
    uint32_t flags = *(uint32_t*)((char*)o + 8);
    if (flags & 0x40000000u) return false;
    return *(void**)((char*)o + 0x220) == c;
}

static bool CheckCand(void* c) {
    if (!Plausible(c)) return false;
    if (IsPlayerObj(c)) return true;
    if (!g_pred58) return false;
    if (*(void**)((char*)c + 0x2c8)) return g_pred58(c) != 0;
    return false;
}

/* Approximation of WB helper sub_6ebc0: accept object/component that resolves to local player. */
static bool IsPlayerLike6ebc0(void* x) {
    if (!Plausible(x)) return false;
    void* cand = *(void**)((char*)x + 0xb0);
    if (CheckCand(cand)) return true;
    if (g_resolveOwner) {
        cand = g_resolveOwner(x);
        if (CheckCand(cand)) return true;
    }
    cand = *(void**)((char*)x + 0x188);
    if (CheckCand(cand)) return true;
    return false;
}

/* Approximation of WB helper sub_6f350: ctx+0x50(x) or weakptr at x+0x280. */
static bool IsPlayerLike6f350(void* x) {
    if (!Plausible(x)) return false;
    if (g_getObjA) {
        void* a = g_getObjA(x);
        if (CheckCand(a)) return true;
    }
    if (g_weakGet) {
        void* b = g_weakGet((char*)x + 0x280);
        if (CheckCand(b)) return true;
    }
    return false;
}

static inline int ClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ---------- hook function pointer types ---------- */
typedef float (*Fn_d980)(void*);
typedef float (*Fn_eab0)(void*);
typedef void (*Fn_d880)(void*, int, float);
typedef void (*Fn_e870)(void*, float);
typedef void (*Fn_da90)(void*, void*);
typedef void (*Fn_cf30)(void*, void*, void*, void*, void*);
typedef int (*Fn_d340)(void*, void*);
typedef int (*Fn_d480)(void*, int, void*);
typedef void (*Fn_d5e0)(void*, void*, void*);
typedef void (*Fn_d710)(void*, void*, void*);
typedef void (*Fn_e040)(void*, float);
typedef void (*Fn_de00)(void*);
typedef int (*Fn_dc90)(void*, void*, void*, uint32_t, float);
typedef int (*Fn_e5d0)(void*, void*, void*, float, float, float, float, float);
typedef void (*Fn_e460)(void*, float);
typedef void (*Fn_ce60)(void*, void*, void*, void*);
typedef int (*Fn_dbe0)(void*);

static Fn_d980 orig_d980 = nullptr;
static Fn_eab0 orig_eab0 = nullptr;
static Fn_d880 orig_d880 = nullptr;
static Fn_e870 orig_e870 = nullptr;
static Fn_da90 orig_da90 = nullptr;
static Fn_cf30 orig_cf30 = nullptr;
static Fn_d340 orig_d340 = nullptr;
static Fn_d480 orig_d480 = nullptr;
static Fn_d5e0 orig_d5e0 = nullptr;
static Fn_d710 orig_d710 = nullptr;
static Fn_e040 orig_e040 = nullptr;
static Fn_de00 orig_de00 = nullptr;
static Fn_dc90 orig_dc90 = nullptr;
static Fn_e5d0 orig_e5d0 = nullptr;
static Fn_e460 orig_e460 = nullptr;
static Fn_ce60 orig_ce60 = nullptr;
static Fn_dbe0 orig_dbe0 = nullptr;

/* ---------- handlers ---------- */

static float Hooked_d980(void* a1) {
    int prev = t_speedDepth++;
    float r = orig_d980 ? orig_d980(a1) : 0.0f;
    --t_speedDepth;
    if (prev == 0 && IsPlayerLike6ebc0(a1)) {
        int k = ClampI(g_speed.load(std::memory_order_acquire), 1, kMaxSpeed);
        if (k > 1) r *= (float)k;
    }
    return r;
}

static float Hooked_eab0(void* a1) {
    int prev = t_speedDepth++;
    float r = orig_eab0 ? orig_eab0(a1) : 0.0f;
    --t_speedDepth;
    if (prev == 0 && IsPlayerLike6ebc0(a1)) {
        int k = ClampI(g_speed.load(std::memory_order_acquire), 1, kMaxSpeed);
        if (k > 1) r *= (float)k;
    }
    return r;
}

static void Hooked_d880(void* a1, int a2, float a3) {
    float v = a3;
    if (IsPlayerLike6ebc0(a1)) {
        int k = ClampI(g_speed.load(std::memory_order_acquire), 1, kMaxSpeed);
        if (k >= 2) v = a3 * (float)k;
    }
    if (orig_d880) orig_d880(a1, a2, v);
}

static void Hooked_e870(void* a1, float a2) {
    if (Plausible(a1)) {
        void* v7 = *(void**)((char*)a1 + 0xb0);
        if (!Plausible(v7)) v7 = nullptr;
        if (!v7 && g_resolveOwner) v7 = g_resolveOwner(a1);
        if (Plausible(v7) && *(void**)((char*)v7 + 0x2c8)) {
            void* c = g_player.load(std::memory_order_acquire);
            if (!c || c != v7) {
                if (g_pred58 && g_pred58(v7)) g_player.store(v7, std::memory_order_release);
            }
        }
    }
    if (IsPlayerLike6ebc0(a1)) {
        int k = ClampI(g_speed.load(std::memory_order_acquire), 1, kMaxSpeed);
        if (k < 2 || (g_jump.load(std::memory_order_acquire) >= 1 && g_jumpSuppress.load(std::memory_order_acquire))) k = 1;
        void* c = g_player.load(std::memory_order_acquire);
        if (Plausible(c)) {
            if (k >= 2) {
                *(float*)((char*)c + 0x68) = (float)k;
                g_speedWritten.store(true, std::memory_order_release);
            } else if (g_speedWritten.load(std::memory_order_acquire)) {
                *(float*)((char*)c + 0x68) = 1.0f;
                g_speedWritten.store(false, std::memory_order_release);
            }
        }
    }
    if (orig_e870) orig_e870(a1, a2);
}

static void Hooked_da90(void* a1, void* a2) {
    if (orig_da90) orig_da90(a1, a2);
    if (!Plausible(a2)) return;
    if (!IsPlayerObj(a2)) return;
    int k = ClampI(g_speed.load(std::memory_order_acquire), 1, kMaxSpeed);
    bool suppress = (k < 2) || (g_jump.load(std::memory_order_acquire) >= 1 && g_jumpSuppress.load(std::memory_order_acquire));
    if (suppress) {
        if (g_speedWritten.load(std::memory_order_acquire)) *(float*)((char*)a2 + 0x68) = 1.0f;
    } else {
        *(float*)((char*)a2 + 0x68) = (float)k;
    }
}

static void Hooked_cf30(void* a1, void* a2, void* a3, void* a4, void* a5) {
    if (Plausible(a2)) {
        void* v12 = nullptr;
        if (Plausible(a1) && g_getObjA) v12 = g_getObjA(a1);
        void* v17 = nullptr;
        void* v18 = nullptr;
        if (g_weakGet) {
            v17 = g_weakGet((char*)a2 + 0xb2c);
            v18 = g_weakGet((char*)a2 + 0xb34);
        }
        void* v27;
        void* v26;
        if (kMode15c == 1) { v27 = v18; v26 = v17; } else { v27 = v17; v26 = v18; }
        bool w28 = IsPlayerObj(v12);
        bool w27b = IsPlayerObj(v27);
        if (kMode15c == 2) w27b = IsPlayerObj(v26);
        int slot1 = g_inv.load(std::memory_order_acquire);
        int mult = g_dmg.load(std::memory_order_acquire);
        if (mult > kMaxDamage) mult = kMaxDamage;
        if (w28 && slot1 >= 1) {
            *(uint32_t*)((char*)a2 + 0xe0) = 0;
            uint16_t f = *(uint16_t*)((char*)a2 + 6);
            f = (uint16_t)((f | 8u) & ~0x10u);
            *(uint16_t*)((char*)a2 + 6) = f;
        } else if (!w28 && w27b && mult >= 2) {
            float* p = (float*)((char*)a2 + 0xe0);
            float v = *p;
            if (v > 0.0f && std::isfinite(v)) {
                float r = v * (float)mult;
                if (std::isfinite(r)) *p = r;
            }
            *(uint16_t*)((char*)a2 + 6) &= (uint16_t)~0x8u;
        }
    }
    if (orig_cf30) orig_cf30(a1, a2, a3, a4, a5);
}

static int Hooked_d340(void* a1, void* a2) {
    if (g_skill.load(std::memory_order_acquire) >= 1 && Plausible(a1) && g_getObjA) {
        void* o = g_getObjA(a1);
        if (IsPlayerObj(o)) { g_skillObj.store(a1, std::memory_order_release); return 1; }
    }
    return orig_d340 ? orig_d340(a1, a2) : 0;
}

static int Hooked_d480(void* a1, int a2, void* a3) {
    if (g_skill.load(std::memory_order_acquire) >= 1 && Plausible(a1) && g_getObjA) {
        void* o = g_getObjA(a1);
        if (IsPlayerObj(o)) { g_skillObj.store(a1, std::memory_order_release); return 1; }
    }
    return orig_d480 ? orig_d480(a1, a2, a3) : 0;
}

static void Hooked_d5e0(void* a1, void* a2, void* a3) {
    if (g_skill.load(std::memory_order_acquire) >= 1 && IsPlayerObj(a1)) return;
    if (orig_d5e0) orig_d5e0(a1, a2, a3);
}

static void Hooked_d710(void* a1, void* a2, void* a3) {
    if (g_skill.load(std::memory_order_acquire) >= 1 && Plausible(a1)) {
        void* c1 = g_player.load(std::memory_order_acquire);
        void* c2 = g_skillObj.load(std::memory_order_acquire);
        if (c1 || c2) {
            void* cur = a1;
            for (int i = 0; i <= 3 && Plausible(cur); ++i) {
                if ((c1 && cur == c1) || (c2 && cur == c2)) return;
                uint32_t flags = *(uint32_t*)((char*)cur + 8);
                if (flags & 0x40000000u) break;
                if (i == 3) break;
                cur = *(void**)((char*)cur + 0x20);
            }
        }
    }
    if (orig_d710) orig_d710(a1, a2, a3);
}

static int Hooked_dc90(void* a1, void* a2, void* a3, uint32_t a4, float a5) {
    if (g_stateCounter.load(std::memory_order_acquire) >= 1 && g_jump.load(std::memory_order_acquire) >= 1 && IsPlayerObj(a1)) {
        g_predCounter.fetch_add(1, std::memory_order_acq_rel);
        return 1;
    }
    return orig_dc90 ? orig_dc90(a1, a2, a3, a4, a5) : 0;
}

static int Hooked_e5d0(void* a1, void* a2, void* a3, float v0, float v1, float v2, float v3, float v4) {
    if (kMode158 != 0 && (kMode158 & 1) == 0) return orig_e5d0 ? orig_e5d0(a1, a2, a3, v0, v1, v2, v3, v4) : 0;
    if (g_jumpCount.load(std::memory_order_acquire) <= 0 && g_stateCounter.load(std::memory_order_acquire) < 1)
        return orig_e5d0 ? orig_e5d0(a1, a2, a3, v0, v1, v2, v3, v4) : 0;
    if (g_jump.load(std::memory_order_acquire) < 1 || !Plausible(a1)) return orig_e5d0 ? orig_e5d0(a1, a2, a3, v0, v1, v2, v3, v4) : 0;
    bool hit = IsPlayerObj(a1);
    if (!hit) {
        void* c = g_player.load(std::memory_order_acquire);
        if (c && Plausible(a1) && *(void**)((char*)a1 + 0xb0) == c) hit = true;
    }
    if (!hit && g_resolveOwner) {
        void* r = g_resolveOwner(a1);
        if (Plausible(r)) {
            if (IsPlayerObj(r)) hit = true;
            else if (*(void**)((char*)r + 0x2c8) && g_pred58 && g_pred58(r)) { g_player.store(r, std::memory_order_release); hit = true; }
        }
    }
    if (hit) {
        if (Plausible(a2)) *(float*)a2 = 1.0f;
        if (Plausible(a3)) *(uint8_t*)a3 = 1;
        return 1;
    }
    return orig_e5d0 ? orig_e5d0(a1, a2, a3, v0, v1, v2, v3, v4) : 0;
}

static void Hooked_e460(void* a1, float a2) {
    if (g_jumpArmed.load(std::memory_order_acquire) && (kMode158 == 0 || (kMode158 & 2) != 0) && Plausible(a1) && g_jump.load(std::memory_order_acquire) >= 1) {
        void* r = g_weakGet ? g_weakGet((char*)a1 + 0xd8) : nullptr;
        if (Plausible(r) && IsPlayerLike6ebc0(r)) {
            *(uint32_t*)((char*)a1 + 0x28) = 0;
            *(uint32_t*)((char*)a1 + 0x2c) = 0;
            *(uint32_t*)((char*)a1 + 0x34) = 0x41200000u;
            g_jumpArmed.store(false, std::memory_order_release);
        }
    }
    if (orig_e460) orig_e460(a1, a2);
}

static void Hooked_de00(void* a1) {
    if (g_jump.load(std::memory_order_acquire) >= 1 && Plausible(a1) && IsPlayerLike6f350(a1) && g_resolveSub) {
        void* sub = g_resolveSub((char*)a1 + 0x188);
        if (Plausible(sub)) {
            uint8_t state = *(uint8_t*)((char*)sub + 0x4d);
            uint8_t type = *(uint8_t*)((char*)sub + 0xba);
            bool v5 = false;
            bool v7 = false;
            if (type == 2) {
                if (state == 1) {
                    v7 = true;
                } else if (state == 16) {
                    v5 = true;
                    *(uint8_t*)((char*)sub + 0x4d) = 1;
                    v7 = true;
                }
            }
            if (v7) {
                *(uint32_t*)((char*)a1 + 0x1018) = 0;
                g_stateCounter.fetch_add(1, std::memory_order_acq_rel);
            }
            if (orig_de00) orig_de00(a1);
            if (v7) {
                int c = g_stateCounter.load(std::memory_order_acquire);
                if (c >= 1) g_stateCounter.fetch_sub(1, std::memory_order_acq_rel);
            }
            if (v5) {
                if (*(uint8_t*)((char*)sub + 0x4d) == 1) *(uint8_t*)((char*)sub + 0x4d) = state;
            }
            return;
        }
    }
    if (orig_de00) orig_de00(a1);
}

static bool ScanActiveArray(void* a1) {
    if (!Plausible(a1)) return false;
    char* base = (char*)a1 + 0x330;
    void* arr = *(void**)base;
    uint32_t count = *(uint32_t*)(base + 8);
    if (!Plausible(arr) || count < 1 || count > 0x40) return false;
    for (uint32_t i = 0; i < count; ++i) {
        char* e = (char*)arr + (size_t)i * 0x40;
        if (*(uint8_t*)e == 0x2b) {
            void* p = *(void**)(e + 0x28);
            uint32_t len = *(uint32_t*)(e + 0x30);
            if (Plausible(p) && len >= 1 && len <= 0x40) {
                for (uint32_t j = 0; j < len; ++j) if (*(uint8_t*)((char*)p + j) == 1) return true;
            }
        }
    }
    return false;
}

static void Hooked_e040(void* a1, float a2) {
    int slot5 = g_jump.load(std::memory_order_acquire);
    bool local = Plausible(a1) && IsPlayerLike6f350(a1);
    if (slot5 >= 1 && local && g_resolveSub) {
        void* sub = g_resolveSub((char*)a1 + 0x188);
        if (Plausible(sub)) {
            uint8_t state = *(uint8_t*)((char*)sub + 0x4d);
            uint8_t type = *(uint8_t*)((char*)sub + 0xba);
            g_jumpSuppress.store(type == 2 && (state == 1 || state == 16), std::memory_order_release);
            bool found = ScanActiveArray(a1);
            bool v28 = false;
            if (found) {
                if (type == 2 && (state == 1 || state == 16)) {
                    *(uint32_t*)((char*)a1 + 0x1018) = 0;
                    if (state == 16) {
                        g_jumpArmed.store(true, std::memory_order_release);
                        g_jumpFlag14a.store(true, std::memory_order_release);
                        g_jumpCount.store(kJumpInit, std::memory_order_release);
                        g_jumpFlag150.store(0, std::memory_order_release);
                    } else {
                        g_jumpArmed.store(false, std::memory_order_release);
                        g_jumpFlag14a.store(false, std::memory_order_release);
                        g_jumpCount.store(0, std::memory_order_release);
                        g_jumpFlag150.store(0, std::memory_order_release);
                    }
                } else {
                    g_jumpArmed.store(false, std::memory_order_release);
                    g_jumpFlag14a.store(false, std::memory_order_release);
                    g_jumpCount.store(0, std::memory_order_release);
                    g_jumpFlag150.store(0, std::memory_order_release);
                }
                v28 = false;
            } else {
                int c = g_jumpCount.load(std::memory_order_acquire);
                if (c >= 1) {
                    if (type == 2 && (state == 1 || (state == 16 && g_jumpArmed.load(std::memory_order_acquire)))) {
                        if ((kMode158 == 0 || (kMode158 & 4) != 0) && state == 1 && g_jumpFlag14a.load(std::memory_order_acquire)) {
                            g_jumpArmed.store(false, std::memory_order_release);
                            g_jumpFlag14a.store(false, std::memory_order_release);
                            g_jumpCount.store(0, std::memory_order_release);
                            Hooked_de00(a1);
                            c = g_jumpCount.load(std::memory_order_acquire);
                            if (c >= 1) {
                                g_jumpCount.store(c - 1, std::memory_order_release);
                                if (c == 1) { g_jumpFlag14a.store(false, std::memory_order_release); g_jumpArmed.store(false, std::memory_order_release); }
                            }
                        } else {
                            g_jumpCount.store(c - 1, std::memory_order_release);
                            if (c == 1) { g_jumpFlag14a.store(false, std::memory_order_release); g_jumpArmed.store(false, std::memory_order_release); }
                        }
                    } else {
                        g_jumpArmed.store(false, std::memory_order_release);
                        g_jumpFlag14a.store(false, std::memory_order_release);
                        g_jumpCount.store(0, std::memory_order_release);
                    }
                }
                v28 = true;
            }
            if (orig_e040) orig_e040(a1, a2);
            uint8_t state2 = *(uint8_t*)((char*)sub + 0x4d);
            uint8_t type2 = *(uint8_t*)((char*)sub + 0xba);
            g_jumpSuppress.store(type2 == 2 && (state2 == 1 || state2 == 16), std::memory_order_release);
            if (state2 == 16 && !(v28 || state == 16)) {
                g_jumpFlag14a.store(false, std::memory_order_release);
                g_jumpCount.store(0, std::memory_order_release);
                g_jumpArmed.store(false, std::memory_order_release);
            }
            return;
        }
    } else if (slot5 <= 0) {
        g_jumpArmed.store(false, std::memory_order_release);
        g_jumpFlag14a.store(false, std::memory_order_release);
        g_jumpFlag150.store(0, std::memory_order_release);
        g_jumpCount.store(0, std::memory_order_release);
        g_jumpSuppress.store(false, std::memory_order_release);
    }
    if (orig_e040) orig_e040(a1, a2);
}

static void Hooked_ce60(void* a1, void* a2, void* a3, void* a4) { if (orig_ce60) orig_ce60(a1, a2, a3, a4); }
static int Hooked_dbe0(void* a1) { return orig_dbe0 ? orig_dbe0(a1) : 0; }

/* ---------- installation ---------- */

static bool IsLibLine(const char* line) {
    const char* p = strstr(line, kLib);
    if (!p) return false;
    if (p > line && p[-1] != '/') return false;
    const char* e = p + strlen(kLib);
    return *e == 0 || *e == '\n' || *e == '\r' || *e == ' ' || *e == '\t';
}

static bool LibBase(uintptr_t* out) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return false;
    char line[768];
    bool found = false;
    uintptr_t best = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (!IsLibLine(line)) continue;
        unsigned long s = 0, e = 0, off = 0;
        char perm[8] = {0};
        if (sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &off) != 4) continue;
        /* Wait for the final guest image: PT_LOAD2 file offset 0x5289000 maps at base+0x528d000.
           Early transient 0x78... x86-style maps have no such offset and must be ignored. */
        if (off == 0x5289000UL && s >= 0x528d000UL) {
            best = (uintptr_t)s - 0x528d000UL; found = true; break;
        }
    }
    fclose(fp);
    if (found && out) *out = best;
    return found;
}

static bool IsLibMapped() { uintptr_t b = 0; return LibBase(&b) && b != 0; }

static bool ResolveHelpers() {
    if (!g_base) return false;
    g_weakGet = (WeakGetFn)(g_base + 0x575204cULL);
    g_getObjA = (void* (*)(void*))(g_base + 0x8bf23bcULL);
    g_pred58 = (int (*)(void*))(g_base + 0x80c5310ULL);
    g_resolveOwner = (void* (*)(void*))(g_base + 0x7ab83e8ULL);
    g_resolveSub = (void* (*)(void*))(g_base + 0x8bf748cULL);
    return true;
}

struct HookDef { uintptr_t rva; const unsigned char* orig; void* repl; void** origSlot; const char* name; };

static const unsigned char kOrig_d980[12] = {0xfd,0x7b,0xbe,0xa9,0xf3,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const unsigned char kOrig_da90[12] = {0xff,0xc3,0x01,0xd1,0xfd,0x7b,0x03,0xa9,0xfd,0xc3,0x00,0x91};
static const unsigned char kOrig_eab0[12] = {0xfd,0x7b,0xbe,0xa9,0xf4,0x4f,0x01,0xa9,0xfd,0x03,0x00,0x91};
static const unsigned char kOrig_e870[12] = {0xee,0x0f,0x18,0xfc,0xed,0xb3,0x00,0x6d,0xeb,0xab,0x01,0x6d};
static const unsigned char kOrig_d880[12] = {0xff,0x83,0x01,0xd1,0xe8,0x0b,0x00,0xfd,0xfd,0x7b,0x02,0xa9};
static const unsigned char kOrig_e040[12] = {0xff,0xc3,0x04,0xd1,0xef,0x3b,0x09,0x6d,0xed,0x33,0x0a,0x6d};
static const unsigned char kOrig_de00[12] = {0xff,0xc3,0x01,0xd1,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
static const unsigned char kOrig_cf30[12] = {0xff,0x83,0x07,0xd1,0xfd,0x7b,0x18,0xa9,0xfd,0x03,0x06,0x91};
static const unsigned char kOrig_d340[12] = {0xff,0x43,0x02,0xd1,0xe8,0x13,0x00,0xfd,0xfd,0x7b,0x03,0xa9};
static const unsigned char kOrig_d480[12] = {0xe8,0x0f,0x1d,0xfc,0xfd,0xfb,0x00,0xa9,0xfd,0x23,0x00,0x91};
static const unsigned char kOrig_dc90[12] = {0xff,0x43,0x05,0xd1,0xe8,0x83,0x00,0xfd,0xfd,0x7b,0x11,0xa9};
static const unsigned char kOrig_e5d0[12] = {0xef,0x3b,0xb6,0x6d,0xed,0x33,0x01,0x6d,0xeb,0x2b,0x02,0x6d};
static const unsigned char kOrig_ce60[12] = {0xfd,0x7b,0xbb,0xa9,0xf9,0x0b,0x00,0xf9,0xfd,0x03,0x00,0x91};
static const unsigned char kOrig_d5e0[12] = {0xff,0x43,0x06,0xd1,0xe8,0x9b,0x00,0xfd,0xfd,0xfb,0x13,0xa9};
static const unsigned char kOrig_d710[12] = {0xff,0x83,0x01,0xd1,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
static const unsigned char kOrig_dbe0[12] = {0xff,0x43,0x01,0xd1,0xfd,0x7b,0x03,0xa9,0xfd,0xc3,0x00,0x91};
static const unsigned char kOrig_e460[12] = {0xff,0x43,0x02,0xd1,0xe8,0x1b,0x00,0xfd,0xfd,0x7b,0x04,0xa9};

static HookDef g_hooks[] = {
    {0x7ad9480ULL, kOrig_d980, (void*)Hooked_d980, (void**)&orig_d980, "d980"},
    {0x8bd7440ULL, kOrig_da90, (void*)Hooked_da90, (void**)&orig_da90, "da90"},
    {0x9a81e50ULL, kOrig_eab0, (void*)Hooked_eab0, (void**)&orig_eab0, "eab0"},
    {0x9a96574ULL, kOrig_e870, (void*)Hooked_e870, (void**)&orig_e870, "e870"},
    {0x9aa20d8ULL, kOrig_d880, (void*)Hooked_d880, (void**)&orig_d880, "d880"},
    {0x9aba3b0ULL, kOrig_e040, (void*)Hooked_e040, (void**)&orig_e040, "e040"},
    {0x9abf54cULL, kOrig_de00, (void*)Hooked_de00, (void**)&orig_de00, "de00"},
    {0x9ae20e4ULL, kOrig_cf30, (void*)Hooked_cf30, (void**)&orig_cf30, "cf30"},
    {0x9bcd994ULL, kOrig_d340, (void*)Hooked_d340, (void**)&orig_d340, "d340"},
    {0x9bcded0ULL, kOrig_d480, (void*)Hooked_d480, (void**)&orig_d480, "d480"},
    {0x9d01714ULL, kOrig_dc90, (void*)Hooked_dc90, (void**)&orig_dc90, "dc90"},
    {0x9d50ed4ULL, kOrig_e5d0, (void*)Hooked_e5d0, (void**)&orig_e5d0, "e5d0"},
    {0xa34498cULL, kOrig_ce60, (void*)Hooked_ce60, (void**)&orig_ce60, "ce60"},
    {0xaa141e0ULL, kOrig_d5e0, (void*)Hooked_d5e0, (void**)&orig_d5e0, "d5e0"},
    {0xaa19250ULL, kOrig_d710, (void*)Hooked_d710, (void**)&orig_d710, "d710"},
    {0xacca228ULL, kOrig_dbe0, (void*)Hooked_dbe0, (void**)&orig_dbe0, "dbe0"},
    {0xacca7f8ULL, kOrig_e460, (void*)Hooked_e460, (void**)&orig_e460, "e460"},
};
static const int kHookCount = (int)(sizeof(g_hooks) / sizeof(g_hooks[0]));
static bool g_installed[sizeof(g_hooks) / sizeof(g_hooks[0])] = {false};

static int InstallAll() {
    if (!g_base) {
        if (!LibBase(&g_base) || !g_base) return 0;
        ResolveHelpers();
        BYZC_LOGI("libUnreal base=0x%lx", (unsigned long)g_base);
    }
    int done = 0;
    for (int i = 0; i < kHookCount; ++i) {
        if (g_installed[i]) { ++done; continue; }
        void* va = (void*)(g_base + g_hooks[i].rva);
        if (memcmp(va, g_hooks[i].orig, 12) != 0) {
            BYZC_LOGW("hook %s drift at %p", g_hooks[i].name, va);
            continue;
        }
        int rc = DobbyHook(va, g_hooks[i].repl, g_hooks[i].origSlot);
        if (rc != 0) { BYZC_LOGW("hook %s DobbyHook rc=%d", g_hooks[i].name, rc); continue; }
        g_installed[i] = true;
        ++done;
        BYZC_LOGI("hook %s installed at %p", g_hooks[i].name, va);
    }
    return done;
}

static std::atomic<bool> g_workerStarted{false};
static void* WorkerThread(void*) {
    while (!IsLibMapped()) usleep(200 * 1000);
    usleep(500 * 1000);
    for (int i = 0; i < 150; ++i) {
        int done = InstallAll();
        if (done == kHookCount) { BYZC_LOGI("all %d hooks installed", done); break; }
        usleep(200 * 1000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    bool expect = false;
    if (g_workerStarted.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, WorkerThread, nullptr) == 0) pthread_detach(th);
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL Java_com_starry_magic_byzc_ByzcHooks_nativeSync(
        JNIEnv* env, jclass cls, jint invincible, jint damage, jint skill, jint speed, jint jump) {
    (void)env; (void)cls;
    g_inv.store(invincible != 0 ? 1 : 0, std::memory_order_release);
    g_dmg.store(ClampI((int)damage, 1, kMaxDamage), std::memory_order_release);
    g_skill.store(skill != 0 ? 1 : 0, std::memory_order_release);
    g_speed.store(ClampI((int)speed, 1, kMaxSpeed), std::memory_order_release);
    g_jump.store(jump != 0 ? 1 : 0, std::memory_order_release);
    BYZC_LOGI("state inv=%d dmg=%d skill=%d speed=%d jump=%d", invincible != 0, damage, skill != 0, speed, jump != 0);
}

extern "C" JNIEXPORT jstring JNICALL Java_com_starry_magic_byzc_ByzcHooks_nativeStatus(JNIEnv* env, jclass cls) {
    (void)cls;
    int n = 0;
    for (int i = 0; i < kHookCount; ++i) if (g_installed[i]) ++n;
    char buf[256];
    snprintf(buf, sizeof(buf), "s1:%d|s2:%d|s3:%d|s4:%d|s5:%d|hooks:%d/%d",
             g_inv.load(), g_dmg.load(), g_skill.load(), g_speed.load(), g_jump.load(), n, kHookCount);
    return env->NewStringUTF(buf);
}
