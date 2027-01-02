// ============================================================================
//  BlfxMod.cpp — 爆裂防线（com.muyegame.blfx）新菜单 blfx 私有 hook 实现
//  复刻自 1.03.01 已验收 BlfxMod.cpp 的三项零 hook 字段路线，并按 1.03.02 热更 DLL 逐项核对：
//    1 伤害倍率 1..100（1=关）：活怪 zbMonster.curHp 钳到 maxHp/倍率（有效血量 1/N）
//    2 无敌 Toggle          ：zbCombatDefense.immunityDuration 置高（伤害入口 CalcWallDamage 判 Immune，血条不动）
//                             + curHp 钉回 maxHp 作绕过路径兜底
//    3 战斗加速 1..10（1=关）：写 zbCombatSpeed.speed1/2/3 + timeScale，切换时校正 accumTime
//  铁律：
//    · HybridCLR 内部调用绕过 methodPointer（旧版 Dobby 采样 0 命中）⇒ 零 hook 纯字段写入。
//    · zbSafeLong（40B: obf@0 key@8 sob@16 skey@24）/ zbSafeFloat（20B: 0/4/8/12）双影子同写，
//      否则 getter 不一致会触发 zbCheatContext.ReportCheat。
//    · 热更会改字段类型（1.26881：zbMonster.maxHp/shieldHp 从 zbSafeLong 变普通 long）⇒
//      读写前用 il2cpp_field_get_type 判定是否 zbSafeLong，不能假定固定类型。
//    · 偏移全部 il2cpp_field_get_offset 运行时计算，无写死字段偏移；不 patch libil2cpp.so。
//    · 不做反作弊屏蔽/上报拦截，不落诊断文件，不加旧功能之外的项目。
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <setjmp.h>
#include <unistd.h>

#include <atomic>
#include <vector>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>

#define LOG_TAG "BlfxMod"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

static const char* const kIl2cppLib = "libil2cpp.so";

// ---- IL2CPP C API 类型 ----
using domain_get_t = void* (*)();
using domain_get_assemblies_t = void** (*)(void*, size_t*);
using assembly_get_image_t = void* (*)(void*);
using class_from_name_t = void* (*)(void*, const char*, const char*);
using class_get_field_t = void* (*)(void*, const char*);
using class_get_method_t = void* (*)(void*, const char*, int);
using domain_assembly_open_t = void* (*)(void*, const char*);
using thread_attach_t = void* (*)(void*);
using thread_current_t = void* (*)();
using field_get_offset_t = int (*)(void*);
using field_static_get_t = void (*)(void*, void*);
using field_static_set_t = void (*)(void*, void*);
using object_get_class_t = void* (*)(void*);
using set_time_scale_t = void (*)(float, void*);

using class_get_fields_t = void* (*)(void*, void**);
using field_get_name_t = const char* (*)(void*);
using field_get_type_t = void* (*)(void*);
using class_from_type_t = void* (*)(void*);

static domain_get_t g_domainGet = nullptr;
static domain_get_assemblies_t g_domainAsms = nullptr;
static assembly_get_image_t g_asmImage = nullptr;
static class_from_name_t g_classFromName = nullptr;
static class_get_field_t g_classField = nullptr;
static class_get_method_t g_classMethod = nullptr;
static domain_assembly_open_t g_asmOpen = nullptr;
static class_get_fields_t g_classFields = nullptr;
static field_get_name_t g_fieldName = nullptr;
static field_get_type_t g_fieldGetType = nullptr;
static class_from_type_t g_classFromType = nullptr;
static thread_attach_t g_threadAttach = nullptr;
static thread_current_t g_threadCurrent = nullptr;
static field_get_offset_t g_fieldOffset = nullptr;
static field_static_get_t g_fieldStaticGet = nullptr;
static field_static_set_t g_fieldStaticSet = nullptr;
static object_get_class_t g_objClass = nullptr;
static std::atomic<bool> g_apiReady{false};
static std::atomic<bool> g_threadStarted{false};

// ---- 功能状态（默认全关/1，未开启时不改任何游戏字段与 timeScale） ----
static std::atomic<int>  g_dmgMul{1};
static std::atomic<bool> g_inv{false};
static std::atomic<int>  g_speed{1};

// ---- 仅保护本 worker 探针/字段读写窗口的信号兜底（非本窗口故障转交原处理器） ----
static int s_resolveAttempts = 0;
static inline bool triesNext() { return (++s_resolveAttempts) < 90; }

static __thread sigjmp_buf t_jb;
static __thread volatile sig_atomic_t t_inGuard = 0;
static struct sigaction g_prevSegv;
static struct sigaction g_prevBus;

static void BlfxSigHandler(int sig, siginfo_t* si, void* ctx) {
    if (t_inGuard) {
        t_inGuard = 0;
        siglongjmp(t_jb, 1);
        return;
    }
    const struct sigaction* prev = (sig == SIGSEGV) ? &g_prevSegv : &g_prevBus;
    if ((prev->sa_flags & SA_SIGINFO) && prev->sa_sigaction) {
        prev->sa_sigaction(sig, si, ctx);
        return;
    }
    if (prev->sa_handler != SIG_DFL && prev->sa_handler != SIG_IGN && prev->sa_handler != nullptr) {
        prev->sa_handler(sig);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void InstallGuardSignals() {
    struct sigaction sa{};
    sa.sa_sigaction = BlfxSigHandler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &g_prevSegv);
    sigaction(SIGBUS, &sa, &g_prevBus);
}

template <typename F>
static bool Guarded(F fn) {
    if (t_inGuard) { fn(); return true; }
    if (sigsetjmp(t_jb, 1) != 0) { t_inGuard = 0; return false; }
    t_inGuard = 1;
    fn();
    t_inGuard = 0;
    return true;
}

static int64_t NowMs() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool IsLibMapped(const char* lib) {
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, lib)) { found = true; break; }
    }
    fclose(fp);
    return found;
}

static bool ResolveIl2cppApi() {
    if (g_apiReady.load()) return true;
    void* h = dlopen(kIl2cppLib, RTLD_NOW | RTLD_NOLOAD);
    if (!h) h = dlopen(kIl2cppLib, RTLD_NOW);
    if (!h) return false;
    g_domainGet       = reinterpret_cast<domain_get_t>(dlsym(h, "il2cpp_domain_get"));
    g_domainAsms      = reinterpret_cast<domain_get_assemblies_t>(dlsym(h, "il2cpp_domain_get_assemblies"));
    g_asmImage        = reinterpret_cast<assembly_get_image_t>(dlsym(h, "il2cpp_assembly_get_image"));
    g_classFromName   = reinterpret_cast<class_from_name_t>(dlsym(h, "il2cpp_class_from_name"));
    g_classField      = reinterpret_cast<class_get_field_t>(dlsym(h, "il2cpp_class_get_field_from_name"));
    g_classMethod     = reinterpret_cast<class_get_method_t>(dlsym(h, "il2cpp_class_get_method_from_name"));
    g_asmOpen         = reinterpret_cast<domain_assembly_open_t>(dlsym(h, "il2cpp_domain_assembly_open"));
    g_threadAttach    = reinterpret_cast<thread_attach_t>(dlsym(h, "il2cpp_thread_attach"));
    g_threadCurrent   = reinterpret_cast<thread_current_t>(dlsym(h, "il2cpp_thread_current"));
    g_classFields     = reinterpret_cast<class_get_fields_t>(dlsym(h, "il2cpp_class_get_fields"));
    g_fieldName       = reinterpret_cast<field_get_name_t>(dlsym(h, "il2cpp_field_get_name"));
    g_fieldOffset     = reinterpret_cast<field_get_offset_t>(dlsym(h, "il2cpp_field_get_offset"));
    g_fieldStaticGet  = reinterpret_cast<field_static_get_t>(dlsym(h, "il2cpp_field_static_get_value"));
    g_fieldStaticSet  = reinterpret_cast<field_static_set_t>(dlsym(h, "il2cpp_field_static_set_value"));
    g_objClass        = reinterpret_cast<object_get_class_t>(dlsym(h, "il2cpp_object_get_class"));
    // 可选：字段类型判定（热更把 zbSafeLong 字段改成普通 long 时用来自适应读写方式）
    g_fieldGetType    = reinterpret_cast<field_get_type_t>(dlsym(h, "il2cpp_field_get_type"));
    g_classFromType   = reinterpret_cast<class_from_type_t>(dlsym(h, "il2cpp_class_from_type"));
    const bool ok = g_domainGet && g_domainAsms && g_asmImage && g_classFromName && g_classField &&
                    g_fieldOffset && g_fieldStaticGet && g_fieldStaticSet && g_objClass && g_threadAttach &&
                    g_classFields && g_fieldName;
    if (ok) {
        g_apiReady.store(true);
        LOGI("[blfx] il2cpp api ready handle=%p field_static_set=%p", h, reinterpret_cast<void*>(g_fieldStaticSet));
    }
    return ok;
}

// ---- zbSafeLong / zbSafeFloat 双影子读写（不改 key，双份 obf 同写同值） ----
static inline int64_t RdI64(const void* base, size_t off) {
    int64_t v;
    memcpy(&v, static_cast<const char*>(base) + off, sizeof(v));
    return v;
}
static inline int32_t RdI32(const void* base, size_t off) {
    int32_t v;
    memcpy(&v, static_cast<const char*>(base) + off, sizeof(v));
    return v;
}
static inline void WrI64(void* base, size_t off, int64_t v) {
    memcpy(static_cast<char*>(base) + off, &v, sizeof(v));
}
static inline void WrI32(void* base, size_t off, int32_t v) {
    memcpy(static_cast<char*>(base) + off, &v, sizeof(v));
}
static inline void* RdPtr(const void* base, size_t off) {
    if (!base || !off) return nullptr;
    void* p = nullptr;
    memcpy(&p, static_cast<const char*>(base) + off, sizeof(p));
    return p;
}
static inline int64_t SlRead(const void* p) {
    return RdI64(p, 0) ^ RdI64(p, 8);
}
static inline void SlWrite(void* p, int64_t v) {
    const int64_t k = RdI64(p, 8);
    const int64_t sk = RdI64(p, 24);
    WrI64(p, 0, v ^ k);
    WrI64(p, 16, v ^ sk);
}
static inline void SlfWrite(void* p, float v) {
    uint32_t x;
    memcpy(&x, &v, sizeof(x));
    const uint32_t k = static_cast<uint32_t>(RdI32(p, 4));
    const uint32_t sk = static_cast<uint32_t>(RdI32(p, 12));
    WrI32(p, 0, static_cast<int32_t>(x ^ k));
    WrI32(p, 8, static_cast<int32_t>(x ^ sk));
}

static bool ClassOfIs(void* obj, void* klass) {
    if (!obj || !klass || !g_objClass) return false;
    return g_objClass(obj) == klass;
}

// ---- 运行时类/字段解析（偏移全部运行时取，零硬编码字段偏移） ----
// 字段枚举兜底：实测部分类（如 zbCombatSystem.sInstance）il2cpp_class_get_field_from_name 返回空，
// 而 il2cpp_class_get_fields 按名枚举可稳定命中（不受字段可见性/静态标志影响）。仅解析阶段调用并缓存。
static void* FindFieldEnum(void* cls, const char* name) {
    if (!cls || !name || !g_classFields || !g_fieldName) return nullptr;
    void* found = nullptr;
    Guarded([&] {
        void* iter = nullptr;
        void* f = nullptr;
        while ((f = g_classFields(cls, &iter)) != nullptr) {
            const char* fn = g_fieldName(f);
            if (fn && strcmp(fn, name) == 0) { found = f; break; }
        }
    });
    return found;
}

static const char* kHotfixAsmNames[] = {
    "Game.dll", "Hotfix.dll", "HotFix.dll", "Assembly-CSharp.dll", "Main.dll",
    "Logic.dll", "scriptdll.dll", "Script.dll", "Assembly-CSharp",
};

static void* ResolveClassRaw(const char* name, const char* memberName, const char* ns) {
    void* found = nullptr;
    Guarded([&] {
        void* domain = g_domainGet();
        if (!domain) return;
        size_t n = 0;
        void** asms = g_domainAsms(domain, &n);
        for (size_t i = 0; asms && i < n && i < 4096 && !found; ++i) {
            void* img = g_asmImage(asms[i]);
            if (!img) continue;
            void* k = g_classFromName(img, ns ? ns : "", name);
            if (!k || !memberName) { if (k) found = k; continue; }
            // 优先官方按名查询；仅未命中时走字段枚举兜底（FindFieldEnum 全字段扫较慢）
            void* f = g_classField ? g_classField(k, memberName) : nullptr;
            if (f || FindFieldEnum(k, memberName)) found = k;
        }
        });
    return found;
}

static size_t FieldOff(void* cls, const char* field) {
    if (!cls || !g_classField || !g_fieldOffset) return 0;
    size_t off = 0;
    Guarded([&] {
        void* f = g_classField(cls, field);
        if (f) off = static_cast<size_t>(g_fieldOffset(f));
    });
    return off;
}

static void* g_clsSafeLong = nullptr;

static void* FieldPtr(void* cls, const char* field) {
    if (!cls || !field) return nullptr;
    void* f = nullptr;
    Guarded([&] {
        if (g_classField) f = g_classField(cls, field);
        if (!f) f = FindFieldEnum(cls, field);
    });
    return f;
}

static size_t FieldOffOf(void* f) {
    if (!f || !g_fieldOffset) return 0;
    size_t off = 0;
    Guarded([&] { off = static_cast<size_t>(g_fieldOffset(f)); });
    return off;
}

// 热更会把字段类型从 zbSafeLong 改成普通 long（1.26881 热更：zbMonster.maxHp/shieldHp）⇒ 按字段实际类型选读写方式
static bool FieldIsSafeLong(void* f) {
    if (!f || !g_fieldGetType || !g_classFromType || !g_clsSafeLong) return false;
    bool r = false;
    Guarded([&] {
        void* t = g_fieldGetType(f);
        void* c = t ? g_classFromType(t) : nullptr;
        r = (c != nullptr && c == g_clsSafeLong);
    });
    return r;
}

static inline int64_t LongRd(const void* p, bool safe) {
    return safe ? SlRead(p) : RdI64(p, 0);
}
static inline void LongWr(void* p, bool safe, int64_t v) {
    if (safe) SlWrite(p, v);
    else WrI64(p, 0, v);
}
static inline float FltRd(const void* p) {
    float v;
    memcpy(&v, p, sizeof(v));
    return v;
}
static inline void FltWr(void* p, float v) {
    memcpy(p, &v, sizeof(v));
}

static void* g_clsCombatSystem = nullptr;
static void* g_clsCombatData = nullptr;
static void* g_clsCombatMonster = nullptr;
static void* g_clsMonster = nullptr;
static void* g_clsDefense = nullptr;
static void* g_clsSpeed = nullptr;
static void* g_clsTime = nullptr;

static void* g_fSInstance = nullptr;
static void* g_fSpeed1 = nullptr;
static void* g_fSpeed2 = nullptr;
static void* g_fSpeed3 = nullptr;
static void* g_miSetTimeScale = nullptr;
static set_time_scale_t g_setTimeScale = nullptr;

static size_t g_offCombatData = 0, g_offDefense = 0, g_offMonsters = 0, g_offActiveList = 0;
static size_t g_offDefCurHp = 0, g_offDefMaxHp = 0, g_offMonCurHp = 0, g_offMonMaxHp = 0;
static size_t g_offSysAccumTime = 0, g_offSysStartServer = 0;
static size_t g_offDefImmunityDur = 0;
static void* g_fDefCurHp = nullptr;
static void* g_fDefMaxHp = nullptr;
static void* g_fMonCurHp = nullptr;
static void* g_fMonMaxHp = nullptr;
static bool g_defCurSafe = false, g_defMaxSafe = false, g_monCurSafe = false, g_monMaxSafe = false;

static std::atomic<bool> g_fieldOk{false};

static void ResolveTargets() {
    Guarded([&] {
    if (!g_clsMonster) g_clsMonster = ResolveClassRaw("zbMonster", "curHp", "");
    if (!g_clsDefense) g_clsDefense = ResolveClassRaw("zbCombatDefense", "curHp", "");
    if (!g_clsSpeed) g_clsSpeed = ResolveClassRaw("zbCombatSpeed", "speed1", "");
    if (!g_clsCombatSystem) g_clsCombatSystem = ResolveClassRaw("zbCombatSystem", "combatData", "");
    if (!g_clsCombatData) g_clsCombatData = ResolveClassRaw("zbCombatData", "defense", "");
    if (!g_clsCombatMonster) g_clsCombatMonster = ResolveClassRaw("zbCombatMonster", "ActiveList", "");

    if (!g_clsTime) {
        void* t = ResolveClassRaw("Time", "set_timeScale", "UnityEngine");
        if (!t) {
            Guarded([&] {
                void* d = g_domainGet();
                size_t n = 0;
                void** asms = d ? g_domainAsms(d, &n) : nullptr;
                for (size_t i = 0; asms && i < n && !t; ++i) {
                    void* img = g_asmImage(asms[i]);
                    if (!img) continue;
                    t = g_classFromName(img, "UnityEngine", "Time");
                }
            });
        }
        g_clsTime = t;
    }

    if (!g_clsMonster || !g_clsDefense || !g_clsSpeed || !g_clsCombatSystem ||
        !g_clsCombatData || !g_clsCombatMonster || !g_clsTime) return;
    if (!g_clsSafeLong) g_clsSafeLong = ResolveClassRaw("zbSafeLong", "_obfValue", "");

    // 1.03.02 热更后运行期单例静态字段名从 sInstance 变为 Instance（实测 fields[1] name='Instance' off=8），两名都尝试
    if (!g_fSInstance) {
        g_fSInstance = g_classField ? g_classField(g_clsCombatSystem, "sInstance") : nullptr;
        if (!g_fSInstance) g_fSInstance = FindFieldEnum(g_clsCombatSystem, "sInstance");
        if (!g_fSInstance && g_classField) g_fSInstance = g_classField(g_clsCombatSystem, "Instance");
        if (!g_fSInstance) g_fSInstance = FindFieldEnum(g_clsCombatSystem, "Instance");
    }
    if (!g_fSpeed1) {
        g_fSpeed1 = g_classField(g_clsSpeed, "speed1");
        g_fSpeed2 = g_classField(g_clsSpeed, "speed2");
        g_fSpeed3 = g_classField(g_clsSpeed, "speed3");
    }
    if (!g_miSetTimeScale && g_classMethod) {
        g_miSetTimeScale = g_classMethod(g_clsTime, "set_timeScale", 1);
        // MethodInfo->methodPointer 位于结构首字段（IL2CPP 标准布局）
        if (g_miSetTimeScale) {
            void* fp = nullptr;
            memcpy(&fp, g_miSetTimeScale, sizeof(fp));
            g_setTimeScale = reinterpret_cast<set_time_scale_t>(fp);
        }
    }

    if (!g_offCombatData) g_offCombatData = FieldOff(g_clsCombatSystem, "combatData");
    if (!g_offDefense) g_offDefense = FieldOff(g_clsCombatData, "defense");
    if (!g_offMonsters) g_offMonsters = FieldOff(g_clsCombatData, "monsters");
    if (!g_offActiveList) g_offActiveList = FieldOff(g_clsCombatMonster, "ActiveList");
    if (!g_offDefCurHp) g_offDefCurHp = FieldOff(g_clsDefense, "curHp");
    if (!g_offDefMaxHp) g_offDefMaxHp = FieldOff(g_clsDefense, "maxHp");
    if (!g_offMonCurHp) g_offMonCurHp = FieldOff(g_clsMonster, "curHp");
    if (!g_offMonMaxHp) g_offMonMaxHp = FieldOff(g_clsMonster, "maxHp");
    if (!g_fDefCurHp) g_fDefCurHp = FieldPtr(g_clsDefense, "curHp");
    if (!g_fDefMaxHp) g_fDefMaxHp = FieldPtr(g_clsDefense, "maxHp");
    if (!g_fMonCurHp) g_fMonCurHp = FieldPtr(g_clsMonster, "curHp");
    if (!g_fMonMaxHp) g_fMonMaxHp = FieldPtr(g_clsMonster, "maxHp");
    g_defCurSafe = FieldIsSafeLong(g_fDefCurHp);
    g_defMaxSafe = FieldIsSafeLong(g_fDefMaxHp);
    g_monCurSafe = FieldIsSafeLong(g_fMonCurHp);
    g_monMaxSafe = FieldIsSafeLong(g_fMonMaxHp);
    if (!g_offDefImmunityDur) g_offDefImmunityDur = FieldOff(g_clsDefense, "immunityDuration");
    if (!g_offSysAccumTime) g_offSysAccumTime = FieldOff(g_clsCombatSystem, "accumTime");
    if (!g_offSysStartServer) g_offSysStartServer = FieldOff(g_clsCombatSystem, "startServerTime");

    const bool ok = g_fSpeed1 && g_fSpeed2 && g_fSpeed3 &&
                    g_offCombatData && g_offDefense && g_offMonsters && g_offActiveList &&
                    g_offDefCurHp && g_offDefMaxHp && g_offMonCurHp && g_offMonMaxHp &&
                    g_offSysAccumTime && g_offSysStartServer;
    if (ok && !g_fieldOk.exchange(true)) {
        LOGI("[blfx] field route ready setTimeScale=%p sInstField=%p safeLong=%d monHp=%d/%d defHp=%d/%d immOff=%zu",
             reinterpret_cast<void*>(g_setTimeScale), g_fSInstance, g_clsSafeLong ? 1 : 0,
             g_monCurSafe ? 1 : 0, g_monMaxSafe ? 1 : 0, g_defCurSafe ? 1 : 0, g_defMaxSafe ? 1 : 0,
             g_offDefImmunityDur);
    }
    });
}

// List<T> 布局（IL2CPP）：items@0x10、size@0x18；数组对象元素起始@0x20
#define BLFX_LIST_ITEMS 0x10
#define BLFX_LIST_SIZE  0x18
#define BLFX_ARR_DATA   0x20

// 单例实例缓存：Boehm GC 为非移动堆，缓存前校验对象头 klass 与 combatData 归属
static void* g_lastSys = nullptr;
static int64_t s_lastHeapScan = 0;
static void* s_loggedSys = nullptr;

static bool IsCombatSystemObj(void* o) {
    if (!o || !g_clsCombatSystem || !g_objClass) return false;
    bool ok = false;
    Guarded([&] { ok = (g_objClass(o) == g_clsCombatSystem); });
    if (!ok) return false;
    void* data = nullptr;
    Guarded([&] { data = RdPtr(o, g_offCombatData); });
    return data && ClassOfIs(data, g_clsCombatData);
}

// 候选打分：有活怪（ActiveList 非空）的实例优先；其次看防线血量有效
static int ScoreSystemCandidate(void* cand) {
    int score = 0;
    Guarded([&] {
        void* data = RdPtr(cand, g_offCombatData);
        if (!data || !ClassOfIs(data, g_clsCombatData)) return;
        score += 1;
        void* def = g_offDefense ? RdPtr(data, g_offDefense) : nullptr;
        if (def && g_offDefCurHp && g_offDefMaxHp) {
            const int64_t dmax = LongRd(static_cast<char*>(def) + g_offDefMaxHp, g_defMaxSafe);
            const int64_t dcur = LongRd(static_cast<char*>(def) + g_offDefCurHp, g_defCurSafe);
            if (dmax > 0) score += 2;
            if (dcur > 0) score += 2;
        }
        void* mons = g_offMonsters ? RdPtr(data, g_offMonsters) : nullptr;
        if (mons && ClassOfIs(mons, g_clsCombatMonster) && g_offActiveList) {
            void* list = RdPtr(mons, g_offActiveList);
            if (list) {
                const int sz = RdI32(list, BLFX_LIST_SIZE);
                if (sz > 0 && sz < 4096) score += 1000 + sz;
            }
        }
    });
    return score;
}

// HybridCLR 解释类静态数据不总在 klass->static_fields，按 klass 指针在匿名堆内收集候选并打分取活跃战斗实例
static void* FindSystemInHeap() {
    if (!g_clsCombatSystem || !g_clsCombatData || !g_offCombatData) return nullptr;
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;
    struct Range { uintptr_t s, e; };
    std::vector<Range> ranges;
    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        unsigned long long s = 0, e = 0;
        char perm[8] = {0}, path[256] = {0};
        unsigned long long off = 0, inode = 0;
        int n = sscanf(line, "%llx-%llx %7s %llx %*s %llu %255[^\n]", &s, &e, perm, &off, &inode, path);
        if (n < 3) continue;
        if (perm[0] != 'r' || perm[1] != 'w') continue;
        const size_t pl = strlen(path);
        while (pl > 0 && path[pl - 1] == '\n') path[strlen(path) - 1] = 0;
        if (strstr(path, ".so") || strstr(path, "/dev/") || strstr(path, "stack")) continue;
        if (e - s < 65536ULL || e - s > 512ULL * 1024 * 1024) continue;
        ranges.push_back({static_cast<uintptr_t>(s), static_cast<uintptr_t>(e)});
    }
    fclose(fp);

    FILE* mem = fopen("/proc/self/mem", "rb");
    if (!mem) return nullptr;
    const uintptr_t kval = reinterpret_cast<uintptr_t>(g_clsCombatSystem);
    std::vector<unsigned char> buf(4 * 1024 * 1024);
    std::vector<void*> cands;
    uint64_t scanned = 0;
    for (size_t ri = 0; ri < ranges.size() && cands.size() < 64; ++ri) {
        const uintptr_t rs = ranges[ri].s, re = ranges[ri].e;
        for (uintptr_t pos = rs; pos < re && cands.size() < 64; ) {
            const size_t want = static_cast<size_t>((re - pos) < buf.size() ? (re - pos) : buf.size());
            const ssize_t got = pread(fileno(mem), buf.data(), want, static_cast<off_t>(pos));
            if (got < 8) { pos += 4096; continue; }
            scanned += static_cast<uint64_t>(got);
            for (ssize_t j = 0; j + 8 <= got; j += 8) {
                uintptr_t v = 0;
                memcpy(&v, buf.data() + j, sizeof(v));
                if (v != kval) continue;
                void* cand = reinterpret_cast<void*>(pos + static_cast<uintptr_t>(j));
                if (IsCombatSystemObj(cand)) {
                    cands.push_back(cand);
                    if (cands.size() >= 64) break;
                }
            }
            pos += static_cast<uintptr_t>(got) - 64; // 跨块重叠防漏
        }
        if (scanned > 1536ULL * 1024 * 1024) break;
    }
    fclose(mem);
    void* best = nullptr;
    int bestScore = -1;
    for (size_t i = 0; i < cands.size(); ++i) {
        const int sc = ScoreSystemCandidate(cands[i]);
        if (sc > bestScore) { bestScore = sc; best = cands[i]; }
    }
    return best;
}

static void* ReadSystemInstance() {
    // 每场战斗 Instance = new zbCombatSystem()（zbCombatSystem.cs:185/190），旧实例 class 仍匹配，
    // 先查缓存会把整场写入已结束的旧战斗数据（真机实测：屏幕血条 1182，缓存实例仍是 3100/0 怪）。
    // 1) 官方 API 读静态字段
    if (g_fSInstance && g_fieldStaticGet) {
        void* sys = nullptr;
        bool gok = Guarded([&] { g_fieldStaticGet(g_fSInstance, &sys); });
        if (gok && IsCombatSystemObj(sys)) {
            g_lastSys = sys;
            if (sys != s_loggedSys) { s_loggedSys = sys; LOGI("[blfx] sys via=static_api ptr=%p", sys); }
            return sys;
        }
    }
    // 2) HybridCLR 静态块直读：klass->static_fields@0xb8 + 字段静态偏移（API 读不到时的补路）
    if (g_fSInstance && g_clsCombatSystem && g_fieldOffset) {
        int off = -1;
        Guarded([&] { off = g_fieldOffset(g_fSInstance); });
        if (off >= 0) {
            void* sf = nullptr;
            Guarded([&] { sf = RdPtr(g_clsCombatSystem, 0xb8); });
            void* sys = sf ? RdPtr(sf, static_cast<size_t>(off)) : nullptr;
            if (IsCombatSystemObj(sys)) {
                g_lastSys = sys;
                if (sys != s_loggedSys) { s_loggedSys = sys; LOGI("[blfx] sys via=static_block ptr=%p", sys); }
                return sys;
            }
        }
    }
    // 3) 堆扫描兜底（按活怪数打分，避开已结束战斗的旧实例）；两次扫描间沿用上次结果
    const int64_t now = NowMs();
    if (now - s_lastHeapScan >= 800) {
        s_lastHeapScan = now;
        void* found = FindSystemInHeap();
        if (found) {
            g_lastSys = found;
            if (found != s_loggedSys) { s_loggedSys = found; LOGI("[blfx] sys via=heap ptr=%p", found); }
            return found;
        }
    }
    if (g_lastSys && IsCombatSystemObj(g_lastSys)) return g_lastSys;
    g_lastSys = nullptr;
    return nullptr;
}

// ---- 战斗加速：speed1/2/3 + timeScale + accumTime 校正（与 1.03.01 实证公式一致） ----
static int64_t s_lastStartServer = 0;
static int64_t s_battleStartMono = 0;
static std::atomic<int> g_appliedSpeed{1};

static bool WriteSpeedStatics(int mult) {
    if (!g_fieldStaticSet || !g_fSpeed1 || !g_fSpeed2 || !g_fSpeed3) return false;
    float f1, f2, f3;
    if (mult <= 1) { f1 = 1.0f; f2 = 1.5f; f3 = 2.5f; }
    else { f1 = f2 = f3 = static_cast<float>(mult); }
    g_fieldStaticSet(g_fSpeed1, &f1);
    g_fieldStaticSet(g_fSpeed2, &f2);
    g_fieldStaticSet(g_fSpeed3, &f3);
    return true;
}

static int64_t ServerElapsedMs() {
    if (!g_clsCombatSystem || !g_offSysStartServer || !g_fSInstance) return 0;
    void* sys = ReadSystemInstance();
    if (!sys) return 0;
    const int64_t ss = SlRead(static_cast<const char*>(sys) + g_offSysStartServer);
    if (ss <= 0) return 0;
    if (ss != s_lastStartServer) {
        s_lastStartServer = ss;
        s_battleStartMono = NowMs();
        LOGI("[blfx] battle start tracked startServerTime=%lld", static_cast<long long>(ss));
    }
    if (!s_battleStartMono) return 0;
    return NowMs() - s_battleStartMono;
}

static void CorrectAccumTime(float speed3) {
    if (!g_clsCombatSystem || !g_offSysAccumTime) return;
    const int64_t ms = ServerElapsedMs();
    if (ms <= 0) return;
    void* sys = ReadSystemInstance();
    if (!sys) return;
    const float target = (static_cast<float>(ms) / 1000.0f) * speed3;
    SlfWrite(static_cast<char*>(sys) + g_offSysAccumTime, target);
}

static void ApplySpeed(int mult) {
    WriteSpeedStatics(mult);
    if (g_setTimeScale) {
        g_setTimeScale(static_cast<float>(mult), nullptr);
    }
    CorrectAccumTime(mult <= 1 ? 2.5f : static_cast<float>(mult));
}

// ---- 字段路线：无敌=伤害入口免疫 + 钉防线 curHp；倍率压活怪 curHp（每 200ms tick，零 hook） ----
static void FieldApplyTick() {
    if (!g_fieldOk.load()) return;
    const int mul = g_dmgMul.load();
    const bool inv = g_inv.load();
    static bool s_immApplied = false;
    if (mul <= 1 && !inv && !s_immApplied) return;

    void* sys = ReadSystemInstance();
    if (!sys || !g_offCombatData) return;
    void* data = RdPtr(sys, g_offCombatData);
    if (!ClassOfIs(data, g_clsCombatData)) return;

    int nMod = 0, nMon = 0, nInvPin = 0, nImm = 0;
    int64_t dcur = 0, dmax = 0;
    int64_t m0mx = 0, m0cur = 0;
    void* def = g_offDefense ? RdPtr(data, g_offDefense) : nullptr;
    if (def) {
        // 无敌要「血条完全不动」：在伤害入口阻断（CalcWallDamage → ResolveWallImmune 先看 immunityDuration > 0 直接判 Immune），
        // 单靠 200ms 钉 curHp 只能事后回满，血条仍会掉。每 tick 补满以抵消 Update() 按 Time.deltaTime 的递减；
        // 钉 curHp 保留为直写 ApplyValue 等绕过路径的兜底。
        if (inv && g_offDefImmunityDur) {
            char* pi = static_cast<char*>(def) + g_offDefImmunityDur;
            if (FltRd(pi) < 8.0f) FltWr(pi, 8.0f);
            s_immApplied = true;
            nImm = 1;
        } else if (!inv && s_immApplied && g_offDefImmunityDur) {
            FltWr(static_cast<char*>(def) + g_offDefImmunityDur, 0.0f);
            s_immApplied = false;
        }
        if (inv && g_offDefCurHp && g_offDefMaxHp) {
            void* pc = static_cast<char*>(def) + g_offDefCurHp;
            void* pm = static_cast<char*>(def) + g_offDefMaxHp;
            dmax = LongRd(pm, g_defMaxSafe);
            dcur = LongRd(pc, g_defCurSafe);
            if (dmax > 0 && dcur < dmax) {
                LongWr(pc, g_defCurSafe, dmax);
                nInvPin = 1;
            }
        }
    }

    if (mul > 1 && g_offMonsters && g_offActiveList) {
        void* mons = RdPtr(data, g_offMonsters);
        if (ClassOfIs(mons, g_clsCombatMonster)) {
            void* list = RdPtr(mons, g_offActiveList);
            if (list) {
                void* items = RdPtr(list, BLFX_LIST_ITEMS);
                const int size = RdI32(list, BLFX_LIST_SIZE);
                const int cap = items ? RdI32(items, BLFX_LIST_SIZE) : 0;
                if (items && size > 0 && size <= cap && size < 4096) {
                    void** arr = reinterpret_cast<void**>(static_cast<char*>(items) + BLFX_ARR_DATA);
                    for (int i = 0; i < size; ++i) {
                        void* m = arr[i];
                        if (!ClassOfIs(m, g_clsMonster)) continue;
                        ++nMon;
                        void* pc = static_cast<char*>(m) + g_offMonCurHp;
                        void* pm = static_cast<char*>(m) + g_offMonMaxHp;
                        // 热更把 zbMonster.maxHp 从 zbSafeLong 改成普通 long ⇒ 必须按字段类型读，
                        // 否则 XOR 会串到相邻的 shieldHp，得到 maxHp ^ shieldHp。
                        const int64_t mx = LongRd(pm, g_monMaxSafe);
                        const int64_t cur = LongRd(pc, g_monCurSafe);
                        if (nMon == 1) { m0mx = mx; m0cur = cur; }
                        if (mx <= 0 || cur <= 0) continue;
                        int64_t capHp = mx / mul;
                        if (capHp < 1) capHp = 1;
                        if (cur > capHp) {
                            LongWr(pc, g_monCurSafe, capHp);
                            ++nMod;
                        }
                    }
                }
            }
        }
    }

    static int s_effLogs = 0;
    static int64_t s_lastEffLog = 0;
    const int64_t now = NowMs();
    if ((nMod > 0 || nInvPin > 0 || nImm > 0) && (s_effLogs < 8 || now - s_lastEffLog > 15000)) {
        ++s_effLogs;
        s_lastEffLog = now;
        LOGI("[blfx] field effective mul=%d inv=%d monsters=%d clamped=%d invPin=%d imm=%d dcur=%lld dmax=%lld m0=%lld/%lld off=%zu/%zu",
             mul, inv ? 1 : 0, nMon, nMod, nInvPin, nImm,
             static_cast<long long>(dcur), static_cast<long long>(dmax),
             static_cast<long long>(m0cur), static_cast<long long>(m0mx),
             g_offMonCurHp, g_offMonMaxHp);
    }
}

static void* BlfxWorker(void*) {
    InstallGuardSignals();
    int64_t firstMappedAt = 0, lastResolve = 0, lastTrack = 0, lastSpeed = 0, lastDomainTry = 0;
    bool threadAttached = false;
    bool loggedWarmup = false;
    while (true) {
        const int64_t now = NowMs();
        if (!firstMappedAt && IsLibMapped(kIl2cppLib)) firstMappedAt = now;
        // Houdini 转译下预热不足时调 il2cpp 查询会 SIGSEGV：等 lib 映射满 10s 且 domain 稳定后再附加线程
        if (firstMappedAt && now - firstMappedAt >= 10000) {
            if (!g_apiReady.load()) Guarded([&] { ResolveIl2cppApi(); });
        }
        if (g_apiReady.load() && !threadAttached) {
            if (!loggedWarmup) {
                loggedWarmup = true;
                LOGI("[blfx] warmup elapsed, probing domain attach");
            }
            if (now - lastDomainTry >= 1000) {
                lastDomainTry = now;
                bool okAttach = false;
                void* dom = nullptr;
                Guarded([&] {
                    dom = g_domainGet();
                    if (dom && g_threadAttach) {
                        void* t = g_threadAttach(dom);
                        okAttach = (t != nullptr);
                    }
                });
                if (okAttach) {
                    threadAttached = true;
                    LOGI("[blfx] thread attached domain=%p", dom);
                }
            }
        }
        if (threadAttached) {
            if (!g_fieldOk.load()) {
                const int64_t iv = (triesNext() ? 1000 : 3000);
                if (now - lastResolve >= iv) {
                    lastResolve = now;
                    ResolveTargets();
                }
            }
            if (now - lastTrack >= 500) {
                lastTrack = now;
                Guarded([&] { (void)ServerElapsedMs(); });
            }
            const int sp = g_speed.load();
            if (g_fSpeed1 && sp != g_appliedSpeed.load()) {
                bool done = false;
                Guarded([&] { ApplySpeed(sp); done = true; });
                if (done) {
                    g_appliedSpeed.store(sp);
                    float a = 0.f, b = 0.f, c = 0.f;
                    Guarded([&] {
                        if (g_fieldStaticGet) {
                            g_fieldStaticGet(g_fSpeed1, &a);
                            g_fieldStaticGet(g_fSpeed2, &b);
                            g_fieldStaticGet(g_fSpeed3, &c);
                        }
                    });
                    LOGI("[blfx] speed applied=%d statics=%.2f/%.2f/%.2f", sp, a, b, c);
                }
            } else if (sp > 1 && now - lastSpeed >= 1000) {
                lastSpeed = now;
                Guarded([&] { WriteSpeedStatics(sp); });
            }
            Guarded([&] { FieldApplyTick(); });
        }
        usleep(200 * 1000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm;
    (void)reserved;
    if (!g_threadStarted.exchange(true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, BlfxWorker, nullptr) == 0) pthread_detach(th);
        else g_threadStarted.store(false);
    }
    LOGI("[blfx] hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_blfx_BlfxHooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint speed) {
    (void)env;
    (void)cls;
    int d = dmg;
    if (d < 1) d = 1;
    if (d > 100) d = 100;
    int s = speed;
    if (s < 1) s = 1;
    if (s > 10) s = 10;
    const int i = inv != 0 ? 1 : 0;
    const bool changed = (g_dmgMul.load() != d) || (g_inv.load() != (i != 0)) || (g_speed.load() != s);
    g_dmgMul.store(d);
    g_inv.store(i != 0);
    g_speed.store(s);
    if (changed) {
        LOGI("[blfx] state dmg=%d inv=%d speed=%d", d, i, s);
    }
}
