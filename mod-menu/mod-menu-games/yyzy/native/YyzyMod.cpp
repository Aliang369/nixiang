#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <pthread.h>
#include <unistd.h>
#include "dobby.h"

#define YYZY_LOG "[Yyzy]"
#define YYZY_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Yyzy", __VA_ARGS__)
#define YYZY_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Yyzy", __VA_ARGS__)

static const char* kLib = "libil2cpp.so";
static const char* kTag = "[Yyzy]";
static const uintptr_t kHook1Off = 0x147ac1cULL;
static const uintptr_t kHook2Off = 0x147ae74ULL;
static const unsigned char kHook1Orig[12] = {0xf6,0x57,0xbd,0xa9,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9};
static const unsigned char kHook2Orig[12] = {0xf4,0x4f,0xbe,0xa9,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91};

static std::atomic<int> g_damage{1};
static std::atomic<int> g_invincible{0};
static std::atomic<int> g_infiniteCoins{0};
static std::atomic<void*> g_userInfo{nullptr};
static std::atomic<void*> g_charMgr{nullptr};
static std::atomic<int> g_minionInvTableCount{0};
struct MinionInvRecord { void* obj; int off; int32_t oldVal; };
static MinionInvRecord g_minionInvRecords[16];
static std::mutex g_minionInvMu;
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_hook1Installed{false};
static std::atomic<bool> g_hook2Installed{false};
static std::atomic<bool> g_hook1Seen{false};
static uintptr_t g_libBase = 0;

typedef void* (*HookFn)(void*, void*, void*);
static HookFn g_orig1 = nullptr;
static HookFn g_orig2 = nullptr;

struct MethodInfoLayout {
    void* methodPointer;
    void* invoker_method;
    const char* name;
    void* klass;
};

struct FieldInfoLayout {
    const char* name;
    const void* type;
    void* parent;
    int32_t offset;
    uint32_t token;
};

struct FieldCache {
    std::atomic<void*> klass{nullptr};
    std::atomic<int> off{0};
};
static FieldCache g_cRoleInfo;
static FieldCache g_cCurGold;
static FieldCache g_cCharMgrGold;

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
    uintptr_t execBest = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (!IsLibLine(line)) continue;
        unsigned long s = 0, e = 0, off = 0;
        char perm[8] = {0};
        if (sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &off) != 4) continue;
        if (off == 0) {
            if (!found) { best = (uintptr_t)s; found = true; }
            if (strchr(perm, 'x') && !execBest) execBest = (uintptr_t)s;
        }
    }
    fclose(fp);
    if (found && out) *out = execBest ? execBest : best;
    return found;
}

static bool IsLibMapped() {
    uintptr_t b = 0;
    return LibBase(&b) && b != 0;
}

static inline bool Plausible(const void* p) {
    uintptr_t v = (uintptr_t)p;
    if (!v || (v & 7ULL) != 0) return false;
    v &= 0x00FFFFFFFFFFFFFFULL;
    if (v < 0x1000000000ULL) return false;
    return ((v - 0x1000000000ULL) >> 36) <= 0x7FEULL;
}

/* Metadata strings are not 8-byte aligned (e.g. MethodInfo.name can end in 0x...a9). */
static inline bool PlausibleName(const void* p) {
    uintptr_t v = (uintptr_t)p;
    if (!v) return false;
    v &= 0x00FFFFFFFFFFFFFFULL;
    if (v < 0x1000000000ULL) return false;
    return ((v - 0x1000000000ULL) >> 36) <= 0x7FEULL;
}

static inline void* ObjClass(void* obj) {
    if (!Plausible(obj)) return nullptr;
    void* k = *(void**)obj;
    return Plausible(k) ? k : nullptr;
}

static int FindFieldOffsetInClass(void* klass, const char* field) {
    if (!Plausible(klass) || !field) return 0;
    /* Game runtime (MHP-modified) Il2CppClass: fields@0x80, field_count@0x120 (bitflags@0x132 confirms v27 layout), FieldInfo size 0x20 (offset@+0x18). */
    uint16_t count = *(uint16_t*)((char*)klass + 0x120);
    void* fields = *(void**)((char*)klass + 0x80);
    if (!Plausible(fields) || count == 0 || count > 4096) return 0;
    FieldInfoLayout* fi = (FieldInfoLayout*)fields;
    for (uint16_t i = 0; i < count; ++i) {
        const char* nm = fi[i].name;
        if (nm && PlausibleName(nm) && strcmp(nm, field) == 0) {
            int32_t off = fi[i].offset;
            if (off > 0 && off < 0x10000) return off;
        }
    }
    return 0;
}

static int FindFieldOffset(void* klass, const char* field) {
    void* k = klass;
    for (int depth = 0; depth < 16 && Plausible(k); ++depth) {
        int off = FindFieldOffsetInClass(k, field);
        if (off > 0) return off;
        /* Il2CppClass.parent @0x58 (Il2CppClass_1). */
        void* parent = *(void**)((char*)k + 0x58);
        if (parent == k) break;
        k = parent;
    }
    return 0;
}

static int CachedFieldOffset(FieldCache& cache, void* klass, const char* field) {
    if (!klass) return 0;
    if (cache.klass.load(std::memory_order_acquire) == klass) {
        int o = cache.off.load(std::memory_order_acquire);
        if (o > 0) return o;
    }
    int o = FindFieldOffset(klass, field);
    if (o > 0) {
        cache.off.store(o, std::memory_order_release);
        cache.klass.store(klass, std::memory_order_release);
    }
    return o;
}

static bool ReadIntField(void* obj, const char* field, int32_t* out) {
    void* k = ObjClass(obj);
    int off = FindFieldOffset(k, field);
    if (off <= 0) return false;
    if (out) *out = *(int32_t*)((char*)obj + off);
    return true;
}

static bool FloorIntField(void* obj, const char* field, int32_t floorVal) {
    void* k = ObjClass(obj);
    int off = FindFieldOffset(k, field);
    if (off <= 0) return false;
    int32_t* p = (int32_t*)((char*)obj + off);
    if (*p < floorVal) *p = floorVal;
    return true;
}

static int SideOf(void* obj) {
    if (!Plausible(obj)) return 0;
    void* k = ObjClass(obj);
    int io = FindFieldOffset(k, "infoInit");
    if (io <= 0) return 0;
    void* info = *(void**)((char*)obj + io);
    if (!Plausible(info)) return 0;
    int32_t monsterId = 0;
    if (!ReadIntField(info, "monsterId", &monsterId)) return 0;
    return monsterId == 0 ? 1 : -1;
}

static int RoleSide(void* roleObj) {
    if (!Plausible(roleObj)) return 0;
    void* k = ObjClass(roleObj);
    int ho = FindFieldOffset(k, "heroItem");
    if (ho <= 0) return 0;
    void* hero = *(void**)((char*)roleObj + ho);
    return SideOf(hero);
}

/* Hook1 x1 is the interpreter wrapper: *x1 is the real MethodInfo (v27 layout: name@0x10, klass@0x18). */
static MethodInfoLayout* UnwrapMethodInfo(void* x1) {
    if (!Plausible(x1)) return nullptr;
    void* p = *(void**)x1;
    if (!Plausible(p)) return nullptr;
    void* k = *(void**)((char*)p + 0x18);
    if (!Plausible(k)) return nullptr;
    return (MethodInfoLayout*)p;
}

static const char* ClassNameOf(void* x1) {
    MethodInfoLayout* m = UnwrapMethodInfo(x1);
    if (!m) return nullptr;
    const char* n = *(const char**)((char*)m->klass + 0x10);
    return PlausibleName(n) ? n : nullptr;
}

static const char* MethodNameOf(void* x1) {
    MethodInfoLayout* m = UnwrapMethodInfo(x1);
    if (!m) return nullptr;
    const char* n = m->name;
    return PlausibleName(n) ? n : nullptr;
}

static void FlushUserInfoGold(void) {
    void* u = g_userInfo.load(std::memory_order_acquire);
    if (!Plausible(u)) return;
    void* k = ObjClass(u);
    int ro = CachedFieldOffset(g_cRoleInfo, k, "roleInfo");
    if (ro <= 0) return;
    void* ri = *(void**)((char*)u + ro);
    if (!Plausible(ri)) return;
    void* rk = ObjClass(ri);
    int co = CachedFieldOffset(g_cCurGold, rk, "curgold");
    if (co <= 0) return;
    int32_t* p = (int32_t*)((char*)ri + co);
    if (*p < 99999) *p = 99999;
}

static void FlushCharMgrGold(void) {
    void* cm = g_charMgr.load(std::memory_order_acquire);
    if (!Plausible(cm)) return;
    void* k = ObjClass(cm);
    int go = CachedFieldOffset(g_cCharMgrGold, k, "gold");
    if (go <= 0) return;
    int32_t* p = (int32_t*)((char*)cm + go);
    if (*p < 99999) *p = 99999;
}

static inline bool Eq(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }
static inline bool IsOneOf(const char* m, const char* a, const char* b = nullptr, const char* c = nullptr,
                           const char* d = nullptr, const char* e = nullptr) {
    return Eq(m, a) || (b && Eq(m, b)) || (c && Eq(m, c)) || (d && Eq(m, d)) || (e && Eq(m, e));
}

static void MulMinIntIfNegative(int32_t* p, int s1, int32_t floorVal) {
    int32_t v = *p;
    if (v >= 0) return;
    int32_t prod = (int32_t)((uint32_t)v * (uint32_t)s1);
    if (prod <= floorVal) prod = floorVal;
    *p = prod;
}

static void ApplyRules(void* mi, void* a3) {
    const char* cls = ClassNameOf(mi);
    const char* m = MethodNameOf(mi);
    if (!mi || !a3) return;
    if (!cls || !m) return;
    const int s1 = g_damage.load(std::memory_order_relaxed);
    const int s2 = g_invincible.load(std::memory_order_relaxed);
    const int s3 = g_infiniteCoins.load(std::memory_order_relaxed);
    const bool combat = (s1 > 1 || s2 > 0);
    float* a3f = (float*)a3;
    int32_t* a3i = (int32_t*)a3;
    void* o0 = *(void**)a3;
    if (Eq(cls, "HeroItem")) {
        if (combat && Eq(m, "UpdateHp") && s2 >= 1 && SideOf(o0) == 1 && a3f[2] < 0.0f) {
            a3f[2] = 0.0f;
        }
    } else if (Eq(cls, "RoleControl")) {
        if (combat && IsOneOf(m, "HurtRoleNomalWithArmor", "HurtRoleNomal")) {
            void* o1 = *(void**)((char*)a3 + 8);
            int side0 = RoleSide(o0);
            int side1 = RoleSide(o1);
            if (side1 == 1 && s2 >= 1) {
                a3f[4] = 0.0f;
            } else if (s1 > 1 && side0 == 1 && side1 == -1) {
                float d = a3f[4];
                if (d > 0.0f) {
                    double v = (double)s1 * (double)d;
                    if (v > 100000000.0) v = 100000000.0;
                    a3f[4] = (float)v;
                }
            }
        } else if (combat && Eq(m, "Hurt")) {
            int side0 = RoleSide(o0);
            if (side0 == 1 && s2 >= 1) {
                a3f[2] = 0.0f;
            } else if (side0 == -1 && s1 > 1) {
                float d = a3f[2];
                if (d > 0.0f) {
                    double v = (double)s1 * (double)d;
                    if (v > 100000000.0) v = 100000000.0;
                    a3f[2] = (float)v;
                }
            }
        }
    } else if (Eq(cls, "UserInfo")) {
        if (IsOneOf(m, "SetCurHp", "UpdateHp", "UpdateGold", "SaveRoleInfo")) {
            if (Plausible(o0)) g_userInfo.store(o0, std::memory_order_release);
            if (s3 >= 1) {
                FlushUserInfoGold();
                if (Eq(m, "UpdateGold") && (a3i[2] & 0x80000000)) a3f[2] = 0.0f;
            }
            if (Eq(m, "UpdateHp") && s2 >= 1 && (a3i[2] & 0x80000000)) a3f[2] = 0.0f;
        }
    } else if (Eq(cls, "SlaveEntity")) {
        if (combat) {
            int side = 0;
            bool sideOk = ReadIntField(o0, "side", &side);
            if (Eq(m, "Hurt")) {
                if (s2 >= 1 && sideOk && side == 0) {
                    if (a3i[6] < 0) a3i[6] = 100000;
                } else if (s1 > 1 && sideOk && side != 0) {
                    MulMinIntIfNegative(&a3i[6], s1, -100000000);
                }
            } else if (Eq(m, "ChangeHp") && s2 >= 1) {
                if (sideOk && side == 0 && (a3i[2] & 0x80000000)) a3f[2] = 0.0f;
            }
        }
    } else if (Eq(cls, "GameEntity")) {
        if (combat) {
            int team = 0;
            bool teamOk = ReadIntField(o0, "<Team>k__BackingField", &team);
            if (Eq(m, "Hurt")) {
                if (teamOk && s2 >= 1 && team == 1) {
                    if (a3i[2] >= 1) a3i[2] = 0x7fc00000;
                } else if (teamOk && s1 > 1 && team == 2) {
                    uint32_t v = (uint32_t)a3i[2];
                    if ((int32_t)v >= 1) {
                        uint32_t p = v * (uint32_t)s1;
                        if (p >= 0x5F5E100u) p = 100000000u;
                        a3i[2] = (int32_t)p;
                    }
                }
            } else if (Eq(m, "ChangeHp") && s2 >= 1) {
                if (teamOk && team == 1 && (a3i[2] & 0x80000000)) a3f[2] = 0.0f;
            }
        }
    } else if (Eq(cls, "SlaveRoleInfo")) {
        if (s3 >= 1 && IsOneOf(m, "UseGold", "GetGolds", "set_Gold")) {
            if (!Eq(m, "set_Gold")) FloorIntField(o0, "<Gold>k__BackingField", 99999);
            if (Eq(m, "UseGold")) {
                if (a3i[2] >= 1) a3f[2] = 0.0f;
            } else if (Eq(m, "GetGolds")) {
                if (a3i[2] & 0x80000000) a3f[2] = 0.0f;
            } else if (Eq(m, "set_Gold")) {
                if (a3i[2] < 99999) a3i[2] = 99999;
            }
        }
    } else if (Eq(cls, "RoleVo")) {
        if (s3 >= 1 && Eq(m, "ChangeGold")) {
            FloorIntField(o0, "m_Gold", 99999);
            if (a3i[2] & 0x80000000) a3f[2] = 0.0f;
        }
    } else if (Eq(cls, "Minion")) {
        if (combat) {
            int side = 0;
            bool sideOk = ReadIntField(o0, "side", &side);
            if (Eq(m, "Hurt")) {
                if (s2 >= 1 && sideOk && side == 0) {
                    void* k = ObjClass(o0);
                    int io = FindFieldOffset(k, "invincibleState");
                    if (io > 0) {
                        std::lock_guard<std::mutex> lk(g_minionInvMu);
                        int cnt = g_minionInvTableCount.load(std::memory_order_relaxed);
                        if (cnt <= 15) {
                            int32_t* p = (int32_t*)((char*)o0 + io);
                            g_minionInvRecords[cnt].obj = o0;
                            g_minionInvRecords[cnt].off = io;
                            g_minionInvRecords[cnt].oldVal = *p;
                            g_minionInvTableCount.store(cnt + 1, std::memory_order_relaxed);
                            if (*p <= 0) *p = 1;
                        }
                    }
                } else if (s1 > 1 && sideOk && side == 1) {
                    MulMinIntIfNegative(&a3i[6], s1, -100000000);
                }
            } else if (Eq(m, "ChangeHp") && s2 >= 1) {
                if (sideOk && side == 0 && (a3i[2] & 0x80000000)) a3f[2] = 0.0f;
            }
        }
    } else if (Eq(cls, "MinionManager")) {
        if (s2 >= 1 && Eq(m, "PlayerHurt") && (a3i[2] & 0x80000000)) a3f[2] = 0.0f;
    } else if (Eq(cls, "MinionTavernController")) {
        if (s3 >= 1 && IsOneOf(m, "CostPlayerGold", "AddPlayerGold", "AddRoundPlayerGold",
                               "set_PlayerGold", "OnReqBuyTavernExp")) {
            FloorIntField(o0, "playerGold", 99999);
            bool cost = IsOneOf(m, "CostPlayerGold", "AddPlayerGold", "AddRoundPlayerGold");
            if (cost) {
                if (a3i[2] & 0x80000000) a3f[2] = 0.0f;
            } else if (Eq(m, "set_PlayerGold")) {
                if (a3i[2] < 99999) a3i[2] = 99999;
            }
        }
    } else if (Eq(cls, "BBattleCharacterController")) {
        if (combat && Eq(m, "Hurt")) {
            int side = 0;
            bool sideOk = ReadIntField(o0, "side", &side);
            if (sideOk) {
                if (side == 1 && s2 >= 1) {
                    if (a3f[2] > 0.0f) a3f[2] = 0.0f;
                } else if (side == 2 && s1 > 1) {
                    float d = a3f[2];
                    if (d > 0.0f) {
                        double v = (double)s1 * (double)d;
                        if (v > 100000000.0) v = 100000000.0;
                        a3f[2] = (float)v;
                    }
                }
            }
        }
    } else if (Eq(cls, "BCharacterManager")) {
        if (IsOneOf(m, "ChangeGold", "ChooseClass", "NextRound", "SetRound")) {
            if (Plausible(o0)) g_charMgr.store(o0, std::memory_order_release);
            if (s3 >= 1) {
                FloorIntField(o0, "gold", 99999);
                if (Eq(m, "ChangeGold") && (a3i[2] & 0x80000000)) a3f[2] = 0.0f;
            }
        }
    } else if (Eq(cls, "BEventItem_5")) {
        if (s3 >= 1 && IsOneOf(m, "CheckGold", "BuyBItem", "RefreshItems")) FlushCharMgrGold();
    } else if (Eq(cls, "BEventItem_10")) {
        if (s3 >= 1 && Eq(m, "RefreshItems")) FlushCharMgrGold();
    } else if (Eq(cls, "UIDragGroup")) {
        if (s3 >= 1 && Eq(m, "CheckBuyItem")) FlushCharMgrGold();
    } else if (Eq(cls, "UISkillShopItem")) {
        if (s3 >= 1 && Eq(m, "CheckBuyItem")) FlushCharMgrGold();
    } else if (Eq(cls, "BSubEventItem_1")) {
        if (s3 >= 1 && Eq(m, "Enter")) FlushCharMgrGold();
    } else if (Eq(cls, "BShopManager")) {
        if (s3 >= 1 && IsOneOf(m, "EnterShop", "NextRound")) FlushCharMgrGold();
    } else if (Eq(cls, "StorePanel")) {
        if (s3 >= 1 && IsOneOf(m, "OnClickBuyCard", "InitStorePanel", "UpdateBtnColor", "RefreshStore", "BuyCardClick"))
            FlushUserInfoGold();
    } else if (Eq(cls, "MainLayer") || Eq(cls, "MainRecollectLayer")) {
        if (s3 >= 1 && Eq(m, "UpdateInfo")) FlushUserInfoGold();
    } else if (Eq(cls, "RoleInfoItem") || Eq(cls, "RecollectRoleInfoItem")) {
        if (s3 >= 1 && Eq(m, "UpdateRole")) FlushUserInfoGold();
    } else if (Eq(cls, "UpgradeCardPanel")) {
        if (s3 >= 1 && Eq(m, "InitUpgradeCardPanel")) FlushUserInfoGold();
    }

    if (s3 >= 1) FlushUserInfoGold();
}

static void* Hooked1(void* a0, void* mi, void* a3) {
    if (!g_hook1Seen.exchange(true, std::memory_order_relaxed)) {
        YYZY_LOGI("%s hook1 first call", kTag);
    }
    ApplyRules(mi, a3);
    return g_orig1 ? g_orig1(a0, mi, a3) : nullptr;
}

static void* Hooked2(void* a0, void* a1, void* a2) {
    return g_orig2 ? g_orig2(a0, a1, a2) : nullptr;
}

static bool InstallHooks() {
    if (!g_libBase) {
        if (!LibBase(&g_libBase)) return false;
        YYZY_LOGI("%s libil2cpp base=0x%lx", kTag, (unsigned long)g_libBase);
    }
    void* va1 = (void*)(g_libBase + kHook1Off);
    void* va2 = (void*)(g_libBase + kHook2Off);
    if (!g_hook1Installed.load(std::memory_order_acquire)) {
        if (memcmp(va1, kHook1Orig, 12) != 0) {
            YYZY_LOGW("%s hook1 drift at 0x%lx", kTag, (unsigned long)(uintptr_t)va1);
            return false;
        }
        if (DobbyHook(va1, (void*)Hooked1, (void**)&g_orig1) != 0) {
            YYZY_LOGW("%s hook1 dobby fail", kTag);
            return false;
        }
        g_hook1Installed.store(true, std::memory_order_release);
        YYZY_LOGI("%s hook1 installed off=0x%lx handler=%p", kTag, (unsigned long)kHook1Off, va1);
    }
    if (!g_hook2Installed.load(std::memory_order_acquire)) {
        if (memcmp(va2, kHook2Orig, 12) != 0) {
            YYZY_LOGW("%s hook2 drift at 0x%lx", kTag, (unsigned long)(uintptr_t)va2);
            return false;
        }
        if (DobbyHook(va2, (void*)Hooked2, (void**)&g_orig2) != 0) {
            YYZY_LOGW("%s hook2 dobby fail", kTag);
            return false;
        }
        g_hook2Installed.store(true, std::memory_order_release);
        YYZY_LOGI("%s hook2 installed off=0x%lx handler=%p", kTag, (unsigned long)kHook2Off, va2);
    }
    return true;
}

static std::atomic<bool> g_workerStarted{false};
static void* WorkerThread(void*) {
    while (!IsLibMapped()) usleep(200 * 1000);
    g_libReady.store(true, std::memory_order_release);
    YYZY_LOGI("%s libil2cpp mapped", kTag);
    usleep(500 * 1000);
    for (int i = 0; i < 50; ++i) {
        if (InstallHooks()) break;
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

static int ClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void RestoreMinionInv(void) {
    std::lock_guard<std::mutex> lk(g_minionInvMu);
    int n = g_minionInvTableCount.exchange(0, std::memory_order_acq_rel);
    if (n > 16) n = 16;
    for (int i = 0; i < n; ++i) {
        void* o = g_minionInvRecords[i].obj;
        int off = g_minionInvRecords[i].off;
        if (Plausible(o) && off > 0 && off < 0x10000) {
            *(int32_t*)((char*)o + off) = g_minionInvRecords[i].oldVal;
        }
        g_minionInvRecords[i].obj = nullptr;
        g_minionInvRecords[i].off = 0;
        g_minionInvRecords[i].oldVal = 0;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_yyzy_YyzyHooks_nativeSync(JNIEnv* env, jclass cls,
        jint damage, jint invincible, jint infiniteCoins) {
    (void)env; (void)cls;
    int dmg = ClampI(damage, 1, 100);
    int oldInv = g_invincible.load(std::memory_order_acquire);
    int newInv = invincible != 0 ? 1 : 0;
    if (oldInv >= 1 && newInv == 0) RestoreMinionInv();
    g_damage.store(dmg, std::memory_order_release);
    g_invincible.store(newInv, std::memory_order_release);
    g_infiniteCoins.store(infiniteCoins != 0 ? 1 : 0, std::memory_order_release);
    YYZY_LOGI("%s state damage=%d invincible=%d infiniteCoins=%d hook1=%d hook2=%d",
               kTag, dmg, invincible != 0 ? 1 : 0, infiniteCoins != 0 ? 1 : 0,
               g_hook1Installed.load() ? 1 : 0, g_hook2Installed.load() ? 1 : 0);
}
