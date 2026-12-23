// ============================================================================
//  阿瑞斯病毒 2.0.0 (com.zzonegame.aresvirus) — 星光版私有 native hook
//  libarsbd_hook.so：五项功能，按阶段1抓点 1:1 语义
//  libil2cpp.so 与官方原版/斌哥包均字节一致：
//    sha256 b98dbf825a9c1015e532e43dbf8463f0a8951e661d5fcac304c420bd32c04ec8
//    RVA 0x665558 主分发入口 -> HookDispatch
//    RVA 0x6657b8 元数据/栈帧辅助 -> HookAux（透明尾调，保留钩子清单）
//    RVA 0xB7A058 CAndroidJni.GetSignatureMD5Hash -> 返回官方证书 MD5，过游戏自身登录包校验
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "dobby.h"

#ifndef RTLD_NOLOAD
#define RTLD_NOLOAD 4
#endif

#define ARSBD_LOG "Arsbd"
#define TPL_LOG "[Arsbd]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, ARSBD_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, ARSBD_LOG, __VA_ARGS__)

static const uintptr_t kRvaDispatch = 0x665558;
static const uintptr_t kRvaAux = 0x6657b8;
static const uintptr_t kRvaSignatureMd5 = 0xB7A058;
static const uint32_t kWordDispatch = 0xA9BD57F6u;  // stp x22,x21,[sp,#-0x30]!
static const uint32_t kWordAux = 0xA9BE4FF4u;       // stp x20,x19,[sp,#-0x20]!
static const uint32_t kWordSignatureMd5 = 0xD10143FFu; // sub sp,sp,#0x50
static const char* kLibName = "libil2cpp.so";
static const char* kOfficialSigMd5Lower = "e85e45f3f5c4798963e0cbf66392246f";
static const char* kOfficialSigMd5Upper = "E85E45F3F5C4798963E0CBF66392246F";

// ---- 菜单状态（ArsbdHooks.nativeSync 写入） ----
static std::atomic<int> g_damage{1};             // 1 = 原伤害；2..100 = 倍率
static std::atomic<int> g_speed{1};              // 1 = 原速；2..3 = 倍率
static std::atomic<bool> g_invincible{false};
static std::atomic<bool> g_infiniteHealth{false};
static std::atomic<bool> g_noHunger{false};
static std::atomic<int> g_lastSpeedDelta{0};
static std::atomic<bool> g_hooksInstalled{false};

// ---- libil2cpp 导出 API ----
typedef const char* (*FnMethodGetName)(void*);
typedef void* (*FnMethodGetClass)(void*);
typedef const char* (*FnClassGetName)(void*);
typedef void* (*FnClassGetParent)(void*);
typedef void* (*FnClassGetFieldFromName)(void*, const char*);
typedef size_t (*FnFieldGetOffset)(void*);
typedef void* (*FnObjectGetClass)(void*);
typedef void* (*FnClassGetMethodFromName)(void*, const char*, int);
typedef void* (*FnRuntimeInvoke)(void*, void*, void**, void**);
typedef void* (*FnObjectUnbox)(void*);
typedef void* (*FnStringNew)(const char*);

static FnMethodGetName g_methodGetName = nullptr;
static FnMethodGetClass g_methodGetClass = nullptr;
static FnClassGetName g_classGetName = nullptr;
static FnClassGetParent g_classGetParent = nullptr;
static FnClassGetFieldFromName g_classGetFieldFromName = nullptr;
static FnFieldGetOffset g_fieldGetOffset = nullptr;
static FnObjectGetClass g_objectGetClass = nullptr;
static FnClassGetMethodFromName g_classGetMethodFromName = nullptr;
static FnRuntimeInvoke g_runtimeInvoke = nullptr;
static FnObjectUnbox g_objectUnbox = nullptr;
static FnStringNew g_stringNew = nullptr;

static void* (*g_origDispatch)(void*, void*, void**) = nullptr;
static void* (*g_origAux)(void*) = nullptr;
static void* (*g_origSignatureMd5)() = nullptr;
static thread_local bool g_inHelper = false;
static std::mutex g_probeMu;
static bool g_methodArgProbed = false;
static bool g_methodArgDeref = false;

static std::atomic<bool> g_seenDamage{false};
static std::atomic<bool> g_seenInvincible{false};
static std::atomic<bool> g_seenSpeed{false};
static std::atomic<bool> g_seenHealth{false};
static std::atomic<bool> g_seenHunger{false};
static std::atomic<bool> g_seenSignatureMd5{false};

struct RuntimeState {
    std::mutex mu;
    void* curChar = nullptr;
    uint64_t curCharUid = 0;
    void* healthPart = nullptr;
    void* buffPart = nullptr;
    uint64_t monsterUids[64] = {};
    uint32_t monsterNext = 0;
};
static RuntimeState g_state;

// 热路径快读副本：解释器每帧会命中大量非玩家对象，不能每次都拿状态锁或解析类名。
static std::atomic<void*> g_charClass{nullptr};
static std::atomic<size_t> g_charFlagOffset{(size_t)-1};
static std::atomic<size_t> g_charUidOffset{(size_t)-1};
static std::atomic<void*> g_curCharFast{nullptr};
static std::atomic<uint64_t> g_curUidFast{0};

static std::mutex g_speedMu;
static void* g_speedAppliedChar = nullptr;

static std::mutex g_periodicMu;
static bool g_prevInvincible = false;
static bool g_prevNoHunger = false;
static uint64_t g_lastPollMs = 0;
static std::atomic<bool> g_periodicHadState{false};

static const int kNegativeBuffIds[] = {
    6, 12, 13, 14, 15, 16, 17, 19, 22, 27, 28, 50, 51, 52, 53, 55,
    56, 57, 58, 59, 60, 61, 62, 70, 71, 72, 96
};

static inline bool LooksPtr(const void* p) {
    uintptr_t v = (uintptr_t)p;
    return (v & 7u) == 0 && v >= 0x10000ULL && v < 0x0000ffffffff0000ULL;
}

static uintptr_t ReadableEnd(const void* ptr) {
    uintptr_t p = (uintptr_t)ptr;
    if (!p) return 0;
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[1024];
    uintptr_t result = 0;
    while (std::fgets(line, sizeof(line), fp)) {
        unsigned long start = 0, end = 0;
        char perms[8] = {0};
        if (std::sscanf(line, "%lx-%lx %7s", &start, &end, perms) == 3) {
            if (p >= (uintptr_t)start && p < (uintptr_t)end && perms[0] == 'r') {
                result = (uintptr_t)end;
                break;
            }
        }
    }
    std::fclose(fp);
    return result;
}

static bool IsReadableRange(const void* ptr, size_t len) {
    uintptr_t p = (uintptr_t)ptr;
    uintptr_t end = ReadableEnd(ptr);
    return end && p + len >= p && p + len <= end;
}

static bool IsPrintableCString(const char* s) {
    if (!s) return false;
    uintptr_t p = (uintptr_t)s;
    uintptr_t end = ReadableEnd(s);
    if (!end) return false;
    size_t n = 0;
    for (uintptr_t q = p; q < end && n < 128; ++q, ++n) {
        unsigned char c = *(const unsigned char*)q;
        if (c == 0) return n > 0;
        if (c < 0x20 || c == 0x7f) return false;
    }
    return false;
}

template <typename T>
static bool LoadApi(void* handle, const char* name, T* out) {
    void* p = dlsym(handle, name);
    *out = reinterpret_cast<T>(p);
    if (!p) LOGW(TPL_LOG " missing API %s", name);
    return p != nullptr;
}

static bool ResolveIl2CppApi() {
    void* h = dlopen(kLibName, RTLD_NOW | RTLD_NOLOAD);
    if (!h) h = dlopen(kLibName, RTLD_NOW);
    if (!h) {
        LOGW(TPL_LOG " dlopen %s failed: %s", kLibName, dlerror() ? dlerror() : "null");
        return false;
    }
    bool ok = true;
    ok &= LoadApi(h, "il2cpp_method_get_name", &g_methodGetName);
    ok &= LoadApi(h, "il2cpp_method_get_class", &g_methodGetClass);
    ok &= LoadApi(h, "il2cpp_class_get_name", &g_classGetName);
    ok &= LoadApi(h, "il2cpp_class_get_parent", &g_classGetParent);
    ok &= LoadApi(h, "il2cpp_class_get_field_from_name", &g_classGetFieldFromName);
    ok &= LoadApi(h, "il2cpp_field_get_offset", &g_fieldGetOffset);
    ok &= LoadApi(h, "il2cpp_object_get_class", &g_objectGetClass);
    ok &= LoadApi(h, "il2cpp_class_get_method_from_name", &g_classGetMethodFromName);
    ok &= LoadApi(h, "il2cpp_runtime_invoke", &g_runtimeInvoke);
    ok &= LoadApi(h, "il2cpp_object_unbox", &g_objectUnbox);
    ok &= LoadApi(h, "il2cpp_string_new", &g_stringNew);
    return ok;
}

static void* FindTarget(uintptr_t rva, uint32_t expectWord, const char* label) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;
    char line[1024];
    void* fallback = nullptr;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, kLibName)) continue;
        unsigned long start = 0, end = 0, off = 0;
        char perms[8] = {0};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &start, &end, perms, &off) != 4) continue;
        if (rva < (uintptr_t)off || rva >= (uintptr_t)off + ((uintptr_t)end - (uintptr_t)start)) continue;
        void* addr = (void*)((uintptr_t)start + (rva - (uintptr_t)off));
        uint32_t word = *(const uint32_t*)addr;
        if (!fallback) fallback = addr;
        if (word == expectWord) {
            std::fclose(fp);
            LOGI(TPL_LOG " target %s rva=0x%lx va=%p word=0x%08x", label, (unsigned long)rva, addr, word);
            return addr;
        }
    }
    std::fclose(fp);
    if (fallback) {
        LOGW(TPL_LOG " target %s word mismatch at %p got=0x%08x expect=0x%08x", label, fallback, *(const uint32_t*)fallback, expectWord);
    }
    return nullptr;
}

static bool AnyFeatureOn() {
    return g_damage.load() >= 2 || g_speed.load() >= 2 || g_invincible.load() ||
           g_infiniteHealth.load() || g_noHunger.load() || g_lastSpeedDelta.load() != 0;
}

static bool FieldOffset(void* klass, const char* name, size_t* out) {
    for (int i = 0; i < 32 && klass; ++i) {
        void* f = g_classGetFieldFromName(klass, name);
        if (f) {
            *out = g_fieldGetOffset(f);
            return true;
        }
        klass = g_classGetParent(klass);
    }
    return false;
}

static void* FindMethod(void* klass, const char* name, int argc) {
    for (int i = 0; i < 32 && klass; ++i) {
        void* m = g_classGetMethodFromName(klass, name, argc);
        if (m) return m;
        klass = g_classGetParent(klass);
    }
    return nullptr;
}

struct OffsetCacheEntry {
    void* klass = nullptr;
    size_t off = 0;
};
static thread_local OffsetCacheEntry tl_entityCache[16];
static thread_local OffsetCacheEntry tl_uidCache[16];
static thread_local OffsetCacheEntry tl_attackerCache[16];

static bool CachedFieldOffset(OffsetCacheEntry* cache, void* klass, const char* name, size_t* out) {
    for (int i = 0; i < 16; ++i) {
        if (cache[i].klass == klass) {
            *out = cache[i].off;
            return true;
        }
    }
    size_t off = 0;
    if (!FieldOffset(klass, name, &off)) return false;
    for (int i = 0; i < 16; ++i) {
        if (!cache[i].klass) {
            cache[i].klass = klass;
            cache[i].off = off;
            break;
        }
    }
    *out = off;
    return true;
}

struct InvokeResult {
    void* result = nullptr;
    bool ok = false;
};

static InvokeResult InvokeMethod(void* method, void* obj, void** params) {
    InvokeResult out;
    if (!method) return out;
    void* exc = nullptr;
    bool prev = g_inHelper;
    g_inHelper = true;
    void* ret = g_runtimeInvoke(method, obj, params, &exc);
    g_inHelper = prev;
    out.result = ret;
    out.ok = (exc == nullptr);
    return out;
}

static bool ReadBoxedInt(void* boxed, int32_t* out) {
    if (!boxed) return false;
    void* p = g_objectUnbox(boxed);
    if (!p) return false;
    *out = *(const int32_t*)p;
    return true;
}

static uint64_t NowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static void UpdateCurrentCharacter(void* obj) {
    if (!LooksPtr(obj)) return;
    void* klass = g_objectGetClass(obj);
    if (!LooksPtr(klass)) return;
    void* known = g_charClass.load();
    if (!known) {
        const char* cn = g_classGetName(klass);
        if (!cn || std::strcmp(cn, "CCharacter") != 0) return;
        size_t flagOff = 0, uidOff = 0;
        if (!FieldOffset(klass, "m_bIsCurrentCharacter", &flagOff)) return;
        if (!FieldOffset(klass, "m_Uid", &uidOff)) return;
        g_charFlagOffset.store(flagOff);
        g_charUidOffset.store(uidOff);
        g_charClass.store(klass);
        known = klass;
    } else if (klass != known) {
        return;
    }
    {
        std::lock_guard<std::mutex> lk(g_state.mu);
        if (obj == g_state.curChar && g_state.curCharUid != 0) return;
    }
    size_t flagOff = g_charFlagOffset.load();
    size_t uidOff = g_charUidOffset.load();
    if (flagOff == (size_t)-1 || uidOff == (size_t)-1) return;
    if (*(const uint8_t*)((const char*)obj + flagOff) == 0) return;
    uint64_t uid = *(const uint64_t*)((const char*)obj + uidOff);
    std::lock_guard<std::mutex> lk(g_state.mu);
    if (obj != g_state.curChar) {
        g_state.curChar = obj;
        g_state.curCharUid = uid;
        g_state.healthPart = nullptr;
        g_state.buffPart = nullptr;
    } else if (g_state.curCharUid == 0) {
        g_state.curCharUid = uid;
    }
    g_curCharFast.store(g_state.curChar);
    g_curUidFast.store(g_state.curCharUid);
}

static bool IsCurrentPlayerPart(void* obj) {
    if (!LooksPtr(obj)) return false;
    void* klass = g_objectGetClass(obj);
    size_t off = 0;
    if (!CachedFieldOffset(tl_entityCache, klass, "m_pEntity", &off)) return false;
    void* entity = *(void**)((const char*)obj + off);
    if (!LooksPtr(entity)) return false;
    UpdateCurrentCharacter(entity);
    return entity == g_curCharFast.load();
}

static bool IsMonsterUid(uint64_t uid) {
    std::lock_guard<std::mutex> lk(g_state.mu);
    for (int i = 0; i < 64; ++i) {
        if (g_state.monsterUids[i] == uid) return true;
    }
    return false;
}

static void RecordMonsterUid(void* monsterPart) {
    if (!LooksPtr(monsterPart)) return;
    void* klass = g_objectGetClass(monsterPart);
    size_t off = 0, uidOff = 0;
    if (!CachedFieldOffset(tl_entityCache, klass, "m_pEntity", &off)) return;
    void* entity = *(void**)((const char*)monsterPart + off);
    if (!LooksPtr(entity)) return;
    void* entityKlass = g_objectGetClass(entity);
    if (!CachedFieldOffset(tl_uidCache, entityKlass, "m_Uid", &uidOff)) return;
    uint64_t uid = *(const uint64_t*)((const char*)entity + uidOff);
    std::lock_guard<std::mutex> lk(g_state.mu);
    if (uid == g_state.curCharUid) return;
    for (int i = 0; i < 64; ++i) {
        if (g_state.monsterUids[i] == uid) return;
    }
    g_state.monsterUids[g_state.monsterNext & 63u] = uid;
    ++g_state.monsterNext;
}

static bool IsNegativeBuff(int id) {
    for (size_t i = 0; i < sizeof(kNegativeBuffIds) / sizeof(kNegativeBuffIds[0]); ++i) {
        if (kNegativeBuffIds[i] == id) return true;
    }
    return false;
}

static void ApplySpeed(int slot3) {
    void* cur = g_curCharFast.load();
    if (!LooksPtr(cur)) return;
    std::lock_guard<std::mutex> lk(g_speedMu);
    if (g_speedAppliedChar != cur) {
        g_speedAppliedChar = cur;
        g_lastSpeedDelta.store(0);
    }
    int target = 0;
    if (slot3 >= 2) {
        int gear = std::min(slot3, 3);
        target = 100 * gear - 100;
    }
    int last = g_lastSpeedDelta.load();
    int delta = target - last;
    if (delta == 0) return;
    void* klass = g_objectGetClass(cur);
    void* method = FindMethod(klass, "AddPropNum", 4);
    if (!method) {
        LOGW(TPL_LOG " AddPropNum(int,int,int,bool) not found");
        return;
    }
    int32_t kind = 3, id13 = 13, id14 = 14, value = delta;
    uint32_t zero = 0;
    void* p13[4] = {&kind, &id13, &value, &zero};
    InvokeResult r13 = InvokeMethod(method, cur, p13);
    void* p14[4] = {&kind, &id14, &value, &zero};
    InvokeResult r14 = InvokeMethod(method, cur, p14);
    if (r13.ok && r14.ok) {
        g_lastSpeedDelta.store(target);
        if (!g_seenSpeed.exchange(true)) {
            LOGI(TPL_LOG " hit speed slot3=%d delta=%d target=%d", slot3, delta, target);
        }
    } else {
        LOGW(TPL_LOG " AddPropNum invoke failed ok13=%d ok14=%d", r13.ok ? 1 : 0, r14.ok ? 1 : 0);
    }
}

static void DoHealthRefill(void* healthPart) {
    if (!LooksPtr(healthPart)) return;
    void* klass = g_objectGetClass(healthPart);
    void* getCur = FindMethod(klass, "GetCurHP", 0);
    void* getMax = FindMethod(klass, "GetMaxHP", 0);
    void* addHp = FindMethod(klass, "AddHP", 2);
    if (!getCur || !getMax || !addHp) return;
    InvokeResult rc = InvokeMethod(getCur, healthPart, nullptr);
    int32_t cur = 0;
    if (!rc.ok || !ReadBoxedInt(rc.result, &cur)) return;
    InvokeResult rm = InvokeMethod(getMax, healthPart, nullptr);
    int32_t maxHp = 0;
    if (!rm.ok || !ReadBoxedInt(rm.result, &maxHp)) return;
    if (maxHp >= 1 && maxHp - cur > 0) {
        int32_t delta = maxHp - cur;
        void* zero = nullptr;
        void* params[2] = {&delta, &zero};
        InvokeMethod(addHp, healthPart, params);
    }
}

static void DoBuffCleanup(void* buffPart) {
    if (!LooksPtr(buffPart)) return;
    void* klass = g_objectGetClass(buffPart);
    void* getBuff = FindMethod(klass, "GetBuff", 1);
    void* removeBuff = FindMethod(klass, "RemoveBuff", 1);
    if (!getBuff || !removeBuff) return;
    for (size_t i = 0; i < sizeof(kNegativeBuffIds) / sizeof(kNegativeBuffIds[0]); ++i) {
        int32_t id = kNegativeBuffIds[i];
        void* params[1] = {&id};
        InvokeResult got = InvokeMethod(getBuff, buffPart, params);
        if (got.ok && LooksPtr(got.result)) {
            InvokeMethod(removeBuff, buffPart, params);
        }
    }
}

static void DoHealthAndBuffs(void* lifePart) {
    (void)lifePart;
    void* cur = g_curCharFast.load();
    if (!LooksPtr(cur)) return;
    void* health = nullptr;
    void* buff = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_state.mu);
        health = g_state.healthPart;
        buff = g_state.buffPart;
    }
    if (!LooksPtr(health) || !LooksPtr(buff)) {
        void* curKlass = g_objectGetClass(cur);
        void* getPart = FindMethod(curKlass, "GetPart", 1);
        if (!getPart) return;
        if (!LooksPtr(health)) {
            int32_t partId = 6;
            void* params[1] = {&partId};
            InvokeResult r = InvokeMethod(getPart, cur, params);
            if (r.ok && LooksPtr(r.result)) {
                health = r.result;
                std::lock_guard<std::mutex> lk(g_state.mu);
                g_state.healthPart = health;
            }
        }
        if (!LooksPtr(buff)) {
            int32_t partId = 7;
            void* params[1] = {&partId};
            InvokeResult r = InvokeMethod(getPart, cur, params);
            if (r.ok && LooksPtr(r.result)) {
                buff = r.result;
                std::lock_guard<std::mutex> lk(g_state.mu);
                g_state.buffPart = buff;
            }
        }
    }
    if (LooksPtr(health)) DoHealthRefill(health);
    if (LooksPtr(buff)) DoBuffCleanup(buff);
    if (!g_seenHealth.exchange(true)) LOGI(TPL_LOG " hit health slot4=1");
}

static void DoHungerRefill(void* lifePart) {
    if (!LooksPtr(lifePart)) return;
    void* klass = g_objectGetClass(lifePart);
    void* getCur = FindMethod(klass, "GetCurHungry", 0);
    void* getMax = FindMethod(klass, "GetMaxHungry", 0);
    void* addCur = FindMethod(klass, "AddCurHungry", 1);
    if (!getCur || !getMax || !addCur) return;
    InvokeResult rc = InvokeMethod(getCur, lifePart, nullptr);
    int32_t cur = 0;
    if (!rc.ok || !ReadBoxedInt(rc.result, &cur)) return;
    InvokeResult rm = InvokeMethod(getMax, lifePart, nullptr);
    int32_t maxHunger = 0;
    if (!rm.ok || !ReadBoxedInt(rm.result, &maxHunger)) return;
    if (maxHunger >= 1 && maxHunger - cur > 0) {
        int32_t delta = maxHunger - cur;
        void* params[1] = {&delta};
        InvokeMethod(addCur, lifePart, params);
    }
    if (!g_seenHunger.exchange(true)) LOGI(TPL_LOG " hit hunger slot5=1");
}

static void RunPeriodic(void* lifePart) {
    bool inv = g_infiniteHealth.load();
    bool hunger = g_noHunger.load();
    if (!inv && !hunger) {
        std::lock_guard<std::mutex> lk(g_periodicMu);
        if (!g_prevInvincible && !g_prevNoHunger) return;
        uint64_t now = NowMs();
        if (now - g_lastPollMs >= 150) {
            g_lastPollMs = now;
            g_prevInvincible = false;
            g_prevNoHunger = false;
            g_periodicHadState.store(false);
        }
        return;
    }
    g_periodicHadState.store(true);
    bool run = false;
    {
        std::lock_guard<std::mutex> lk(g_periodicMu);
        uint64_t now = NowMs();
        bool prevInv = g_prevInvincible;
        bool prevHunger = g_prevNoHunger;
        if (inv) {
            if (!prevInv) {
                run = true;
            } else if (!hunger) {
                if (now - g_lastPollMs >= 150) run = true;
            } else if (!prevHunger) {
                run = true;
            } else if (now - g_lastPollMs >= 150) {
                run = true;
            }
        } else {
            if (!prevHunger) run = true;
            else if (now - g_lastPollMs >= 150) run = true;
        }
        if (run) {
            g_lastPollMs = now;
            g_prevInvincible = inv;
            g_prevNoHunger = hunger;
        }
    }
    if (!run) return;
    if (inv) DoHealthAndBuffs(lifePart);
    if (hunger) DoHungerRefill(lifePart);
}

static void MaybeMultiplyMonsterDamage(void** args) {
    int slot = g_damage.load();
    if (slot < 2) return;
    int32_t* pDmg = reinterpret_cast<int32_t*>(&args[1]);
    int32_t dmg = *pDmg;
    if (dmg < 1) return;
    bool apply = true;
    void* second = reinterpret_cast<void*>(args[2]);
    if (LooksPtr(second)) {
        void* klass = g_objectGetClass(second);
        size_t off = 0;
        if (klass && CachedFieldOffset(tl_attackerCache, klass, "uAttackerUID", &off)) {
            uint64_t uid = *(const uint64_t*)((const char*)second + off);
            uint64_t playerUid = g_curUidFast.load();
            if (uid != 0 && uid != playerUid && IsMonsterUid(uid)) apply = false;
        }
    }
    if (!apply) return;
    int mult = std::min(slot, 100);
    int64_t product = (int64_t)mult * (int64_t)dmg;
    int32_t out = product > 2000000000LL ? 2000000000 : (int32_t)product;
    *pDmg = out;
    if (!g_seenDamage.exchange(true)) {
        LOGI(TPL_LOG " hit damage slot1=%d dmg=%d -> %d", slot, dmg, out);
    }
}

static bool DetectMethodArg(void* a2) {
    if (!LooksPtr(a2) || !IsReadableRange(a2, 0x30)) return false;
    void* candidates[2] = {a2, nullptr};
    candidates[1] = *(void**)a2;
    for (int i = 0; i < 2; ++i) {
        void* c = candidates[i];
        if (!LooksPtr(c) || !IsReadableRange(c, 0x30)) continue;
        const char* mn = g_methodGetName(c);
        if (!IsPrintableCString(mn)) continue;
        void* klass = g_methodGetClass(c);
        if (!LooksPtr(klass) || !IsReadableRange(klass, 0x18)) continue;
        const char* cn = g_classGetName(klass);
        if (!IsPrintableCString(cn)) continue;
        g_methodArgDeref = (i == 1);
        g_methodArgProbed = true;
        LOGI(TPL_LOG " method arg detected: %s::%s deref=%d", cn, mn, i);
        return true;
    }
    return false;
}

static void* ResolveMethodArg(void* a2) {
    if (!g_methodArgProbed) {
        std::lock_guard<std::mutex> lk(g_probeMu);
        if (!g_methodArgProbed) {
            if (!DetectMethodArg(a2)) {
                LOGW(TPL_LOG " method arg layout not recognized");
                return nullptr;
            }
        }
    }
    // 探测只在首次执行（DetectMethodArg）；热路径绝不能再读 /proc/self/maps。
    if (!LooksPtr(a2)) return nullptr;
    return g_methodArgDeref ? *(void**)a2 : a2;
}

static void* HookDispatch(void* a1, void* a2, void** args) {
    if (!g_origDispatch) return nullptr;
    if (g_inHelper || !AnyFeatureOn() || !a2 || !args) return g_origDispatch(a1, a2, args);
    void* method = ResolveMethodArg(a2);
    if (!LooksPtr(method)) return g_origDispatch(a1, a2, args);
    void* klass = g_methodGetClass(method);
    if (!LooksPtr(klass)) return g_origDispatch(a1, a2, args);
    const char* cn = g_classGetName(klass);
    const char* mn = g_methodGetName(method);
    if (!cn || !mn) return g_origDispatch(a1, a2, args);
    void* self = args[0];

    if (std::strcmp(cn, "CCharacter") == 0) {
        UpdateCurrentCharacter(self);
    } else if (std::strcmp(cn, "CLifePart") == 0) {
        if (std::strcmp(mn, "OnFrameCallback") == 0) {
            if (LooksPtr(self) && IsCurrentPlayerPart(self)) {
                int sp = g_speed.load();
                if (sp >= 2 || g_lastSpeedDelta.load() != 0) ApplySpeed(sp);
                if (g_infiniteHealth.load() || g_noHunger.load() || g_periodicHadState.load()) RunPeriodic(self);
            }
        } else if (std::strcmp(mn, "ReduceCurHungry") == 0 && g_noHunger.load()) {
            if (IsCurrentPlayerPart(self)) {
                *reinterpret_cast<int32_t*>(&args[1]) = 0;
                if (!g_seenHunger.exchange(true)) LOGI(TPL_LOG " hit hunger-block slot5=1");
            }
        }
    } else if (std::strcmp(cn, "CFightPart_Monster") == 0) {
        RecordMonsterUid(self);
        if (std::strcmp(mn, "ReduceHP") == 0) MaybeMultiplyMonsterDamage(args);
    } else if (std::strcmp(cn, "CFightPart_Character") == 0 || std::strcmp(cn, "CFightPart") == 0) {
        bool isReduce = std::strcmp(mn, "ReduceHP") == 0;
        bool isReduceByBuff = std::strcmp(mn, "ReduceHPByBuff") == 0;
        bool needInv = isReduce && g_invincible.load();
        bool needHealth = isReduceByBuff && g_infiniteHealth.load();
        if (needInv || needHealth) {
            bool target = false;
            {
                std::lock_guard<std::mutex> lk(g_state.mu);
                target = LooksPtr(self) && self == g_state.healthPart;
            }
            if (!target) target = IsCurrentPlayerPart(self);
            if (target) {
                *reinterpret_cast<int32_t*>(&args[1]) = 0;
                if (needInv && !g_seenInvincible.exchange(true)) {
                    LOGI(TPL_LOG " hit invincible slot2=1");
                }
            }
        }
    } else if (std::strcmp(cn, "CBuffPart") == 0) {
        if (std::strcmp(mn, "AddBuff") == 0 && g_infiniteHealth.load()) {
            bool target = false;
            {
                std::lock_guard<std::mutex> lk(g_state.mu);
                target = LooksPtr(self) && self == g_state.buffPart;
            }
            if (!target) target = IsCurrentPlayerPart(self);
            if (target) {
                int32_t id = *reinterpret_cast<int32_t*>(&args[1]);
                if (id >= 1 && IsNegativeBuff(id)) {
                    *reinterpret_cast<int32_t*>(&args[1]) = 0;
                }
            }
        }
    } else if (std::strcmp(cn, "CCharacterStateRun") == 0 ||
               std::strcmp(cn, "CCharacterStateRunFast") == 0 ||
               std::strcmp(cn, "CCharacterStateAttack") == 0) {
        if (std::strcmp(mn, "PlayerMove") == 0 && LooksPtr(self)) {
            size_t off = 0;
            if (FieldOffset(klass, "m_pMaster", &off)) {
                void* master = *(void**)((const char*)self + off);
                if (LooksPtr(master)) {
                    UpdateCurrentCharacter(master);
                    ApplySpeed(g_speed.load());
                }
            }
        }
    }
    return g_origDispatch(a1, a2, args);
}

static void* HookAux(void* a1) {
    if (!g_origAux) return nullptr;
    return g_origAux(a1);
}

// 游戏自身登录校验：CLoginScene_Sign 调 CAndroidJni.GetSignatureMD5Hash() 后比对。
// 先调原函数取得游戏按当前证书生成的 32 位 hex 字符串，保留它的大小写格式，
// 仅把 32 个字符替换为官方 ZZone 证书 DER 的 MD5。原函数返回空时用 IL2CPP 建同值字符串。
static void* HookSignatureMd5() {
    void* s = g_origSignatureMd5 ? g_origSignatureMd5() : nullptr;
    if (!LooksPtr(s)) {
        return g_stringNew ? g_stringNew(kOfficialSigMd5Lower) : s;
    }
    int32_t len = *(const int32_t*)((const char*)s + 0x10);
    if (len == 32) {
        uint16_t* chars = (uint16_t*)((char*)s + 0x14);
        char oldHash[33];
        bool upper = false;
        for (int i = 0; i < 32; ++i) {
            uint16_t c = chars[i];
            oldHash[i] = (c >= 0x20 && c < 0x7f) ? (char)c : '?';
            if (c >= 'A' && c <= 'F') upper = true;
        }
        oldHash[32] = 0;
        const char* repl = upper ? kOfficialSigMd5Upper : kOfficialSigMd5Lower;
        for (int i = 0; i < 32; ++i) chars[i] = (uint16_t)(unsigned char)repl[i];
        if (!g_seenSignatureMd5.exchange(true)) {
            LOGI(TPL_LOG " signature md5 check old=%s new=%s", oldHash, repl);
        }
        return s;
    }
    return g_stringNew ? g_stringNew(kOfficialSigMd5Lower) : s;
}

static void* InstallThread(void*) {
    for (int i = 0; i < 600; ++i) {
        void* t1 = FindTarget(kRvaDispatch, kWordDispatch, "dispatch");
        if (t1) break;
        usleep(50000);
    }
    if (!ResolveIl2CppApi()) {
        LOGW(TPL_LOG " resolve il2cpp API failed");
        return nullptr;
    }
    void* t1 = FindTarget(kRvaDispatch, kWordDispatch, "dispatch");
    void* t2 = FindTarget(kRvaAux, kWordAux, "aux");
    void* t3 = FindTarget(kRvaSignatureMd5, kWordSignatureMd5, "signature-md5");
    if (t1 && !g_origDispatch) {
        int rc = DobbyHook(t1, reinterpret_cast<void*>(HookDispatch), reinterpret_cast<void**>(&g_origDispatch));
        LOGI(TPL_LOG " hook dispatch rc=%d orig=%p", rc, g_origDispatch);
    }
    if (t2 && !g_origAux) {
        int rc = DobbyHook(t2, reinterpret_cast<void*>(HookAux), reinterpret_cast<void**>(&g_origAux));
        LOGI(TPL_LOG " hook aux rc=%d orig=%p", rc, g_origAux);
    }
    if (t3 && !g_origSignatureMd5) {
        int rc = DobbyHook(t3, reinterpret_cast<void*>(HookSignatureMd5), reinterpret_cast<void**>(&g_origSignatureMd5));
        LOGI(TPL_LOG " hook signature-md5 rc=%d orig=%p", rc, g_origSignatureMd5);
    }
    if (g_origDispatch) {
        g_hooksInstalled.store(true);
        LOGI(TPL_LOG " hooks ready dispatch=%d aux=%d sig=%d", g_origDispatch != nullptr ? 1 : 0, g_origAux != nullptr ? 1 : 0, g_origSignatureMd5 != nullptr ? 1 : 0);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    pthread_t th;
    if (pthread_create(&th, nullptr, InstallThread, nullptr) == 0) pthread_detach(th);
    LOGI(TPL_LOG " hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_arsbd_ArsbdHooks_nativeSync(JNIEnv* env, jclass cls,
        jint damage, jint speed, jint invincible, jint infiniteHealth, jint noHunger) {
    (void)env; (void)cls;
    int d = (int)damage; if (d < 1) d = 1; if (d > 100) d = 100;
    int s = (int)speed; if (s < 1) s = 1; if (s > 3) s = 3;
    g_damage.store(d);
    g_speed.store(s);
    g_invincible.store(invincible != 0);
    g_infiniteHealth.store(infiniteHealth != 0);
    g_noHunger.store(noHunger != 0);
    LOGI(TPL_LOG " state dmg=%d speed=%d inv=%d health=%d hunger=%d",
         d, s, invincible != 0 ? 1 : 0, infiniteHealth != 0 ? 1 : 0, noHunger != 0 ? 1 : 0);
}
