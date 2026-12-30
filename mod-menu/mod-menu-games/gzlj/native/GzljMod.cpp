/* ================================================================
 *  公主连结 (com.bilibili.priconne) 12.6.1 — 新 mod-menu 私有 native hook（libgzlj_hook.so）
 *  复刻旧 PcrMod.cpp：Time.get_deltaTime 变速 / UnitData.get_Total* 属性 / UnitCtrl.get_IsPlayerUnit 敌我。
 *  两项功能：修改属性（1–9999999999）、全局变速（1–10）。
 *  敌我过滤：IsPlayerUnit 写 side 表；Total* 只读表，未知不改（失败关闭）。
 *  能量/波次/恢复率：passthrough 只计数不改值。
 * ================================================================ */
#include "GzljMod.h"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/StarPtr.h"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;
#define TPL_LOG "[Gzlj]"
#define GZLJ_TARGET_LIB "libil2cpp.so"

static constexpr long long kAttrValMax = 9999999999LL;
static std::atomic<bool> g_ready{false};
static std::atomic<long long> g_attrVal{9999};
static std::atomic<int> g_speedMul{1};
static std::atomic<bool> g_sideReenter{false};
static std::atomic<uint32_t> g_hitsDelta{0};
static std::atomic<uint32_t> g_hitsAttr{0};
static std::atomic<uint32_t> g_hitsBind{0};

typedef float (*GetDeltaTime_t)(void* method);
typedef int32_t (*I32Getter0_t)(void* self, void* method);
typedef int64_t (*I64Getter0_t)(void* self, void* method);
typedef uint8_t (*BoolGetter0_t)(void* self, void* method);

static GetDeltaTime_t g_origDelta = nullptr;
static BoolGetter0_t g_origIsPlayerUnit = nullptr;
static void* g_miIsPlayerUnit = nullptr;

static void* g_unitDataKlass = nullptr;
static void* g_unitCtrlKlass = nullptr;
static void* g_unitParamKlass = nullptr;
static size_t g_offUnitOnCtrl = 0;
static size_t g_offUniqueOnParam = 0;
static bool g_offIsParam = false;

static constexpr int kMaxSide = 96;
struct SideBind {
    void* unitData;
    uint8_t isPlayer;
    uint8_t valid;
};
static SideBind g_sides[kMaxSide];
static std::atomic<int> g_sideN{0};
static std::mutex g_sideMtx;

static void* MethodPointer(void* mi) {
    return mi ? *reinterpret_cast<void**>(mi) : nullptr;
}

static void* FindClassNs(const char* ns, const char* name) {
    auto& api = GetApi();
    size_t n = 0;
    void** asms = nullptr;
    Il2Cpp::SafeProbe([&]() -> bool { asms = api.Assemblies(&n); return true; });
    if (!asms || n == 0) return nullptr;
    for (size_t i = 0; i < n; i++) {
        void* img = nullptr;
        Il2Cpp::SafeProbe([&]() -> bool { img = api.ImageOf(asms[i]); return true; });
        if (!img) continue;
        void* k = nullptr;
        Il2Cpp::SafeProbe([&]() -> bool { k = api.ClassFromName(img, ns, name); return true; });
        if (k) return k;
    }
    return nullptr;
}

static void ClearSides() {
    std::lock_guard<std::mutex> lk(g_sideMtx);
    for (int i = 0; i < g_sideN.load() && i < kMaxSide; i++) g_sides[i] = {};
    g_sideN.store(0);
}

static std::atomic<int64_t> g_lastBindMs{0};

static int64_t NowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void MaybeClearSidesByGap() {
    int64_t now = NowMs();
    if (g_sideN.load() == 0) {
        g_lastBindMs.store(now);
        return;
    }
    int64_t last = g_lastBindMs.exchange(now);
    if (last > 0 && now - last > 30000) {
        ClearSides();
        LOGI("[Gzlj] side session gap %llds -> clear sides", (long long)((now - last) / 1000));
    }
}

static void UpsertSide(void* unitData, uint8_t isPlayer) {
    if (!unitData || !Il2Cpp::IsValidHeapPtr(unitData)) return;
    MaybeClearSidesByGap();
    std::lock_guard<std::mutex> lk(g_sideMtx);
    int n = g_sideN.load();
    for (int i = 0; i < n && i < kMaxSide; i++) {
        SideBind& e = g_sides[i];
        if (e.valid && e.unitData == unitData) {
            e.isPlayer = isPlayer;
            e.valid = 1;
            return;
        }
    }
    if (n >= kMaxSide) {
        g_sides[0] = {unitData, isPlayer, 1};
        LOGW("[Gzlj] side full -> evict slot0");
        return;
    }
    g_sides[n] = {unitData, isPlayer, 1};
    g_sideN.store(n + 1);
    uint32_t lg = g_hitsBind.fetch_add(1) + 1;
    if (lg <= 12 || (lg % 80) == 0)
        LOGI("[Gzlj] side UnitData=%p isPlayer=%u n=%d", unitData, (unsigned)isPlayer, n + 1);
}

static bool ShouldBoostUnit(void* unitData) {
    if (!unitData || !Il2Cpp::IsValidHeapPtr(unitData)) return false;
    if (g_sideReenter.load()) return false;
    std::lock_guard<std::mutex> lk(g_sideMtx);
    int n = g_sideN.load();
    for (int i = 0; i < n && i < kMaxSide; i++) {
        SideBind& e = g_sides[i];
        if (e.valid && e.unitData == unitData) return e.isPlayer != 0;
    }
    return false;
}

static void* ResolveUniqueData(void* paramObj) {
    if (!paramObj || !Il2Cpp::IsValidHeapPtr(paramObj)) return nullptr;
    auto& api = GetApi();
    if (g_offUniqueOnParam == 0 && g_unitParamKlass) {
        size_t uOff = api.FieldOffset(g_unitParamKlass, "<UniqueData>k__BackingField", 0);
        if (uOff == 0) uOff = api.FieldOffset(g_unitParamKlass, "UniqueData", 0);
        if (uOff > 0 && uOff < 0x200) g_offUniqueOnParam = uOff;
    }
    if (g_offUniqueOnParam == 0) return nullptr;
    void* ud = Il2Cpp::ReadPtr(paramObj, g_offUniqueOnParam);
    if (!ud || !Il2Cpp::IsValidHeapPtr(ud)) return nullptr;
    if (g_unitDataKlass && api.object_class && api.object_class(ud) != g_unitDataKlass)
        return nullptr;
    return ud;
}

static void DiscoverOffsetFromInstance(void* unitCtrl) {
    if (g_offUnitOnCtrl != 0 || !unitCtrl || !Il2Cpp::IsValidHeapPtr(unitCtrl)) return;
    auto& api = GetApi();
    if (!api.object_class) return;
    if (!g_unitParamKlass) g_unitParamKlass = FindClassNs("Elements", "UnitParameter");
    Il2Cpp::SafeProbe([&]() -> bool {
        for (size_t off = 0x10; off <= 0x280; off += 8) {
            void* p = Il2Cpp::ReadPtr(unitCtrl, off);
            if (!p || !Il2Cpp::IsValidHeapPtr(p)) continue;
            void* k = api.object_class(p);
            if (!k) continue;
            if (g_unitDataKlass && k == g_unitDataKlass) {
                g_offUnitOnCtrl = off;
                g_offIsParam = false;
                LOGI("[Gzlj] discover UnitCtrl->UnitData @ +0x%zx", off);
                return true;
            }
            if (g_unitParamKlass && k == g_unitParamKlass) {
                void* ud = ResolveUniqueData(p);
                if (!ud) continue;
                g_offUnitOnCtrl = off;
                g_offIsParam = true;
                LOGI("[Gzlj] discover UnitCtrl->UnitParameter @ +0x%zx UniqueData=+0x%zx", off, g_offUniqueOnParam);
                return true;
            }
        }
        LOGW("[Gzlj] discover UnitCtrl slot miss");
        return true;
    });
}

static void* ExtractUnitDataFromCtrl(void* unitCtrl) {
    if (!unitCtrl || !Il2Cpp::IsValidHeapPtr(unitCtrl)) return nullptr;
    if (g_offUnitOnCtrl == 0) DiscoverOffsetFromInstance(unitCtrl);
    if (g_offUnitOnCtrl == 0) return nullptr;
    void* p = Il2Cpp::ReadPtr(unitCtrl, g_offUnitOnCtrl);
    if (!p || !Il2Cpp::IsValidHeapPtr(p)) return nullptr;
    auto& api = GetApi();
    if (!g_offIsParam) {
        if (g_unitDataKlass && api.object_class && api.object_class(p) != g_unitDataKlass)
            return nullptr;
        return p;
    }
    if (g_unitParamKlass && api.object_class && api.object_class(p) != g_unitParamKlass)
        return nullptr;
    return ResolveUniqueData(p);
}

static bool ResolveUnitCtrlOffsets(void* unitCtrlKlass) {
    auto& api = GetApi();
    static const char* kDirect[] = {
        "UnitData", "unitData", "_unitData", "<UnitData>k__BackingField", nullptr};
    static const char* kParam[] = {
        "UnitParameter", "unitParameter", "_unitParameter", "<UnitParameter>k__BackingField", nullptr};
    for (int i = 0; kDirect[i]; i++) {
        size_t off = api.FieldOffset(unitCtrlKlass, kDirect[i], 0);
        if (off > 0 && off < 0x400) {
            g_offUnitOnCtrl = off;
            g_offIsParam = false;
            LOGI("[Gzlj] UnitCtrl.%s @ +0x%zx", kDirect[i], off);
            return true;
        }
    }
    g_unitParamKlass = FindClassNs("Elements", "UnitParameter");
    for (int i = 0; kParam[i]; i++) {
        size_t off = api.FieldOffset(unitCtrlKlass, kParam[i], 0);
        if (off > 0 && off < 0x400) {
            size_t uOff = 0;
            if (g_unitParamKlass) {
                uOff = api.FieldOffset(g_unitParamKlass, "<UniqueData>k__BackingField", 0);
                if (uOff == 0) uOff = api.FieldOffset(g_unitParamKlass, "UniqueData", 0);
            }
            if (uOff == 0) continue;
            g_offUnitOnCtrl = off;
            g_offUniqueOnParam = uOff;
            g_offIsParam = true;
            LOGI("[Gzlj] UnitCtrl.%s @ +0x%zx UniqueData=+0x%zx", kParam[i], off, uOff);
            return true;
        }
    }
    LOGI("[Gzlj] FieldOffset miss -> defer discover on first IsPlayerUnit");
    return false;
}

static uint8_t Hooked_IsPlayerUnit(void* self, void* method) {
    uint8_t v = g_origIsPlayerUnit ? g_origIsPlayerUnit(self, method) : 0;
    if (g_sideReenter.load()) return v;
    if (!self || !Il2Cpp::IsValidHeapPtr(self)) return v;
    if (g_unitCtrlKlass && GetApi().object_class && GetApi().object_class(self) != g_unitCtrlKlass)
        return v;
    g_sideReenter.store(true);
    void* ud = ExtractUnitDataFromCtrl(self);
    if (ud) UpsertSide(ud, v ? 1 : 0);
    g_sideReenter.store(false);
    return v;
}

static float Hooked_get_deltaTime(void* method) {
    float v = g_origDelta ? g_origDelta(method) : 0.016f;
    int mul = g_speedMul.load();
    if (mul > 1) {
        v *= static_cast<float>(mul);
        uint32_t n = g_hitsDelta.fetch_add(1) + 1;
        if (n <= 3 || (n % 400) == 0)
            LOGI("[Gzlj] deltaTime x%d hit#%u", mul, n);
    }
    return v;
}

static constexpr int kI32Slots = 16;
static constexpr int kI64Slots = 4;
static const char* g_i32Name[kI32Slots] = {};
static bool g_i32Boost[kI32Slots] = {};
static std::atomic<uint32_t> g_i32Hits[kI32Slots];
static const char* g_i64Name[kI64Slots] = {};
static bool g_i64Boost[kI64Slots] = {};
static std::atomic<uint32_t> g_i64Hits[kI64Slots];

struct AttrSpec {
    const char* name;
    bool boost;
};

#define GZLJ_I32(N)                                                                             \
    static I32Getter0_t g_origI32_##N = nullptr;                                                \
    static int32_t Hooked_I32_##N(void* self, void* method) {                                   \
        int32_t v = g_origI32_##N ? g_origI32_##N(self, method) : 0;                            \
        uint32_t n = g_i32Hits[N].fetch_add(1, std::memory_order_relaxed) + 1;                  \
        if (!g_i32Boost[N] || !ShouldBoostUnit(self)) return v;                                 \
        int32_t out = (int32_t)g_attrVal.load();                                                         \
        g_hitsAttr.fetch_add(1, std::memory_order_relaxed);                                     \
        if (n <= 6 || (n % 200) == 0)                                                           \
            LOGI("[Gzlj] attr %s hit#%u %d->%d sides=%d",                                       \
                 g_i32Name[N] ? g_i32Name[N] : "?", n, v, out, g_sideN.load());                 \
        return out;                                                                             \
    }

#define GZLJ_I64(N)                                                                             \
    static I64Getter0_t g_origI64_##N = nullptr;                                                \
    static int64_t Hooked_I64_##N(void* self, void* method) {                                   \
        int64_t v = g_origI64_##N ? g_origI64_##N(self, method) : 0;                            \
        uint32_t n = g_i64Hits[N].fetch_add(1, std::memory_order_relaxed) + 1;                  \
        if (!g_i64Boost[N] || !ShouldBoostUnit(self)) return v;                                 \
        int64_t out = (int64_t)g_attrVal.load();                                                \
        g_hitsAttr.fetch_add(1, std::memory_order_relaxed);                                     \
        if (n <= 6 || (n % 200) == 0)                                                           \
            LOGI("[Gzlj] attr %s hit#%u %lld->%lld sides=%d",                                   \
                 g_i64Name[N] ? g_i64Name[N] : "?", n, (long long)v, (long long)out,           \
                 g_sideN.load());                                                               \
        return out;                                                                             \
    }

GZLJ_I32(0) GZLJ_I32(1) GZLJ_I32(2) GZLJ_I32(3) GZLJ_I32(4) GZLJ_I32(5)
GZLJ_I32(6) GZLJ_I32(7) GZLJ_I32(8) GZLJ_I32(9) GZLJ_I32(10) GZLJ_I32(11)
GZLJ_I32(12) GZLJ_I32(13) GZLJ_I32(14) GZLJ_I32(15)
GZLJ_I64(0) GZLJ_I64(1) GZLJ_I64(2) GZLJ_I64(3)

static I32Getter0_t* g_i32Origs[] = {
    &g_origI32_0,  &g_origI32_1,  &g_origI32_2,  &g_origI32_3,  &g_origI32_4,  &g_origI32_5,
    &g_origI32_6,  &g_origI32_7,  &g_origI32_8,  &g_origI32_9,  &g_origI32_10, &g_origI32_11,
    &g_origI32_12, &g_origI32_13, &g_origI32_14, &g_origI32_15,
};
static void* g_i32Hooks[] = {
    (void*)Hooked_I32_0,  (void*)Hooked_I32_1,  (void*)Hooked_I32_2,  (void*)Hooked_I32_3,
    (void*)Hooked_I32_4,  (void*)Hooked_I32_5,  (void*)Hooked_I32_6,  (void*)Hooked_I32_7,
    (void*)Hooked_I32_8,  (void*)Hooked_I32_9,  (void*)Hooked_I32_10, (void*)Hooked_I32_11,
    (void*)Hooked_I32_12, (void*)Hooked_I32_13, (void*)Hooked_I32_14, (void*)Hooked_I32_15,
};
static I64Getter0_t* g_i64Origs[] = {&g_origI64_0, &g_origI64_1, &g_origI64_2, &g_origI64_3};
static void* g_i64Hooks[] = {
    (void*)Hooked_I64_0, (void*)Hooked_I64_1, (void*)Hooked_I64_2, (void*)Hooked_I64_3,
};

static bool HookI32(void* klass, int slot, const AttrSpec& spec) {
    if (slot < 0 || slot >= kI32Slots) return false;
    auto& api = GetApi();
    void* mi = api.GetMethod(klass, spec.name, 0);
    void* fn = MethodPointer(mi);
    if (!fn || !Il2Cpp::IsValidHeapPtr(fn)) return false;
    if (DobbyHook(fn, g_i32Hooks[slot], (void**)g_i32Origs[slot]) != 0) {
        *g_i32Origs[slot] = nullptr;
        return false;
    }
    g_i32Name[slot] = spec.name;
    g_i32Boost[slot] = spec.boost;
    LOGI("[Gzlj] hooked i32 %s (%s)", spec.name, spec.boost ? "boost" : "passthrough");
    return true;
}

static bool HookI64(void* klass, int slot, const AttrSpec& spec) {
    if (slot < 0 || slot >= kI64Slots) return false;
    auto& api = GetApi();
    void* mi = api.GetMethod(klass, spec.name, 0);
    void* fn = MethodPointer(mi);
    if (!fn || !Il2Cpp::IsValidHeapPtr(fn)) return false;
    if (DobbyHook(fn, g_i64Hooks[slot], (void**)g_i64Origs[slot]) != 0) {
        *g_i64Origs[slot] = nullptr;
        return false;
    }
    g_i64Name[slot] = spec.name;
    g_i64Boost[slot] = spec.boost;
    LOGI("[Gzlj] hooked i64 %s (%s)", spec.name, spec.boost ? "boost" : "passthrough");
    return true;
}

static bool InstallHooks() {
    if (g_ready.load()) return true;
    static int64_t s_firstMs = 0;
    int64_t nowMs = NowMs();
    if (s_firstMs == 0) { s_firstMs = nowMs; return false; }
    if (nowMs - s_firstMs < 4000) return false;
    if (!isLibraryLoaded(GZLJ_TARGET_LIB)) {
        static std::atomic<uint32_t> s_wait{0};
        uint32_t w = s_wait.fetch_add(1) + 1;
        if (w <= 3 || (w % 25) == 0) LOGI("[Gzlj] wait %s (%u)", GZLJ_TARGET_LIB, w);
        return false;
    }
    auto& api = GetApi();
    if (!api.Load(GZLJ_TARGET_LIB)) {
        LOGE("[Gzlj] Il2Cpp Api::Load failed");
        return false;
    }
    void* timeCls = FindClassNs("UnityEngine", "Time");
    if (!timeCls) {
        LOGE("[Gzlj] UnityEngine.Time not found");
        return false;
    }
    void* miDelta = api.GetMethod(timeCls, "get_deltaTime", 0);
    void* fnDelta = MethodPointer(miDelta);
    if (!fnDelta || !Il2Cpp::IsValidHeapPtr(fnDelta)) {
        LOGE("[Gzlj] get_deltaTime ptr missing");
        return false;
    }
    if (DobbyHook(fnDelta, (void*)Hooked_get_deltaTime, (void**)&g_origDelta) != 0) {
        LOGE("[Gzlj] DobbyHook get_deltaTime failed");
        g_origDelta = nullptr;
        return false;
    }
    LOGI("[Gzlj] hooked Time.get_deltaTime");

    g_unitCtrlKlass = FindClassNs("Elements", "UnitCtrl");
    g_unitDataKlass = FindClassNs("Elements", "UnitData");
    if (!g_unitCtrlKlass || !g_unitDataKlass) {
        LOGE("[Gzlj] UnitCtrl/UnitData missing");
        return false;
    }
    ResolveUnitCtrlOffsets(g_unitCtrlKlass);
    void* miSide = api.GetMethod(g_unitCtrlKlass, "get_IsPlayerUnit", 0);
    void* fnSide = MethodPointer(miSide);
    if (!fnSide || !Il2Cpp::IsValidHeapPtr(fnSide)) {
        LOGE("[Gzlj] get_IsPlayerUnit missing");
        return false;
    }
    if (DobbyHook(fnSide, (void*)Hooked_IsPlayerUnit, (void**)&g_origIsPlayerUnit) != 0) {
        LOGE("[Gzlj] DobbyHook get_IsPlayerUnit failed");
        g_origIsPlayerUnit = nullptr;
        return false;
    }
    g_miIsPlayerUnit = miSide;
    LOGI("[Gzlj] hooked UnitCtrl.get_IsPlayerUnit off=0x%zx param=%d", g_offUnitOnCtrl, g_offIsParam ? 1 : 0);

    int ok = 0, s64 = 0, s32 = 0;
    static const AttrSpec kI64Specs[] = {
        {"get_TotalHp", true},
        {"get_TotalHpWithoutExtra", true},
    };
    for (const AttrSpec& sp : kI64Specs) {
        if (s64 >= kI64Slots) break;
        if (HookI64(g_unitDataKlass, s64, sp)) { s64++; ok++; }
    }
    static const AttrSpec kI32Specs[] = {
        {"get_TotalAtk", true},
        {"get_TotalDef", true},
        {"get_TotalMagicAtk", true},
        {"get_TotalMagicDef", true},
        {"get_TotalCritical", true},
        {"get_TotalMagicCritical", true},
        {"get_TotalDodge", true},
        {"get_TotalAccuracy", true},
        {"get_TotalPhysicalPenetrate", true},
        {"get_TotalMagicPenetrate", true},
        {"get_TotalLifeSteal", true},
        {"get_TotalHpRecoveryRate", false},
        {"get_TotalEnergyRecoveryRate", false},
        {"get_TotalEnergyReduceRate", false},
        {"get_TotalWaveHpRecovery", false},
        {"get_TotalWaveEnergyRecovery", false},
    };
    for (const AttrSpec& sp : kI32Specs) {
        if (s32 >= kI32Slots) break;
        if (HookI32(g_unitDataKlass, s32, sp)) { s32++; ok++; }
    }
    LOGI("[Gzlj] attr Total* hooks=%d (i64=%d i32=%d)", ok, s64, s32);
    g_ready.store(true);
    LOGI("[Gzlj] ready attrVal=%lld speed x%d", (long long)g_attrVal.load(), g_speedMul.load());
    return true;
}

bool Gzlj_IsReady() { return g_ready.load(); }
bool Gzlj_TryInit() { return InstallHooks(); }

void Gzlj_OnValueChanged(int featNum, long long value) {
    if (featNum == GZLJ_FEAT_ATTR_VAL) {
        if (value < 1) value = 1;
        if (value > kAttrValMax) value = kAttrValMax;
        long long prev = g_attrVal.exchange(value);
        if (prev != value) LOGI("[Gzlj] attrVal=%lld", value);
    } else if (featNum == GZLJ_FEAT_SPEED) {
        int value32 = (int)value;
        if (value32 < 1) value32 = 1;
        if (value32 > 10) value32 = 10;
        int prev = g_speedMul.exchange(value32);
        if (prev != value32) LOGI("[Gzlj] globalSpeed=x%d", value32);
    }
}

void Gzlj_ForceClear() {
    g_speedMul.store(1);
    ClearSides();
}


#include <jni.h>
#include <pthread.h>
#include <unistd.h>

static std::atomic<long long> g_syncAttr{9999};
static std::atomic<int> g_syncSpeed{1};
static std::atomic<bool> g_threadStarted{false};

static void* Gzlj_TickThread(void*) {
    for (;;) {
        usleep(200000);
        Gzlj_TryInit();
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    LOGI("[Gzlj] hook so loaded (JNI_OnLoad)");
    bool expected = false;
    if (g_threadStarted.compare_exchange_strong(expected, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, Gzlj_TickThread, nullptr) == 0) pthread_detach(th);
        else LOGE("[Gzlj] tick thread create failed");
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_gzlj_GzljHooks_nativeSync(JNIEnv* env, jclass cls, jlong attrVal, jint speed) {
    (void)env; (void)cls;
    long long a = attrVal; if (a < 1) a = 1; if (a > kAttrValMax) a = kAttrValMax;
    int s = speed; if (s < 1) s = 1; if (s > 10) s = 10;
    g_syncAttr.store(a, std::memory_order_relaxed);
    g_syncSpeed.store(s, std::memory_order_relaxed);
    static long long prevA = -1; static int prevS = -1;
    if (a != prevA) { prevA = a; Gzlj_OnValueChanged(GZLJ_FEAT_ATTR_VAL, a); }
    if (s != prevS) { prevS = s; Gzlj_OnValueChanged(GZLJ_FEAT_SPEED, s); }
    LOGI("[Gzlj] sync attrVal=%lld globalSpeed=x%d", a, s);
}
