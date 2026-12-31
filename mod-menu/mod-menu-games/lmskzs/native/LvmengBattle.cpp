// ================================================================
//  LvmengBattle.cpp — 绿梦 1.1.4 五项战斗功能（native 执行层）
//
//  1.1.4 的 Assembly-ACT 走 HybridCLR DHE。静态依据（ACT/InitDll.cs）：
//    RuntimeApi.LoadDifferentialHybridAssemblyWithMetaVersion(dll, pdb,
//        主包原始 .mv.bytes, 热更 .mv)
//    返回非 0 即 C03-0706；改 DLL 元数据/方法表会让主包 .mv.bytes 失配。
//  所以执行层不能放回 ACT DLL，必须在 libstarry_magic.so。
//
//  驱动：**只钩 AOT 程序集的 MonoBehaviour.Update**。
//  Assembly-LocalLoader 不在 assets/dhe/*.mv.bytes 的 DHE 名单内，是 AOT；
//  它的 Update 是普通 ARM64 方法，可以按 `void(this)` 安全转发。
//  ACT 的 MonoECS/SystemTime 是 DHE 方法，其 methodPointer 不是普通 AOT 函数；
//  r24 正是在这些指针上装 Dobby 并在解释器帧内 runtime_invoke，UnityMain 崩在
//  anonymous 代码区（0x40006014b000+0x7d0444）。
//
//  所有游戏对象访问都只在 UnityMain 上发生。后台线程只等 il2cpp 就绪、
//  解析 LocalLoader AOT 方法并装钩，不碰任何游戏对象。
//
//  五项落点（1.1.4 静态反推）：
//    ① HP    CompAbility.ServerSetHP(min(输入, maxHP))（setter 自带 Clamp/事件）
//    ② 变速  GameManager.timeSystem：写 <debugSpeed>，再用 ForceChangeGlobalSpeed(1)
//            触发下一拍 FixedUpdate 的 ApplyGlobalSpeed 刷新 CompTime.cameraScale。
//            静态依据：CompTime.CalculateSpeed() 用 cameraScale，只写 debugSpeed 不生效。
//            （DebugChangeSpeed 会立刻 ApplyGlobalSpeed；仅作 Force 缺失时的兜底。）
//    ③ 伤害  CompAbility.GetProperty(44).value 对应的 Property；
//            NumberPropertyProvider.s_Pool.Get() → PushSubValue(Add) → SetValue
//    ④ 技能  set_CurrentUltimateSkillValue / ModifyNormalEnergy(max) / ModifySpecialEnergy(max)
//            （1.1.4 的 Modify* 实为 set：内部 Set*Energy 直接 Clamp 后赋值）
//            + CompMotion.skills 逐项 SetSkillCd/SetSkillCount
//    ⑤ 跳跃  CompMotion.set_JumpInAirCount(99)
//
//  实体：MonoECS.get_mainEntity（官方 getter 已检查 localPlayer/battleEntity.IsValid）
//  → Entity.get_IsValid → Entity_Extensions.GetCompAbility/GetCompMotion。
//  不再手算 Entity 结构体布局，也不再用 object_new 绕过构造函数/对象池。
// ================================================================
#include "LvmengMod.h"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <time.h>

#include <atomic>
#include <climits>
#include <cmath>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "Dobby/dobby.h"

#define LB_TAG "StarryLvmeng"
#define LB_LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LB_TAG, __VA_ARGS__)
#define LB_LOGW(...) __android_log_print(ANDROID_LOG_WARN,  LB_TAG, __VA_ARGS__)
#define LB_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LB_TAG, __VA_ARGS__)

using Il2Cpp::Api;
using Il2Cpp::GetApi;

namespace {

static Api& A() { return GetApi(); }

typedef void* (*UnboxFn)(void*);
typedef void  (*FieldGetFn)(void*, void*, void*);
typedef void  (*FieldSetFn)(void*, void*, const void*);

static UnboxFn    g_unbox = nullptr;
static FieldGetFn g_fget  = nullptr;
static FieldSetFn g_fset  = nullptr;
static bool       g_expTried = false;

static void InitExports() {
    if (g_expTried) return;
    g_expTried = true;
    g_unbox = (UnboxFn)Il2Cpp::ResolveExport("il2cpp_object_unbox");
    g_fget  = (FieldGetFn)Il2Cpp::ResolveExport("il2cpp_field_get_value");
    g_fset  = (FieldSetFn)Il2Cpp::ResolveExport("il2cpp_field_set_value");
    LB_LOGI("battle exports unbox=%p field_get=%p field_set=%p",
            (void*)g_unbox, (void*)g_fget, (void*)g_fset);
}

static long long NowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void SleepMs(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

static bool ReadThreadName(char* out, size_t cap) {
    if (!out || cap == 0) return false;
    out[0] = 0;
    char path[64];
    long tid = (long)syscall(SYS_gettid);
    snprintf(path, sizeof(path), "/proc/self/task/%ld/comm", tid);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, out, cap - 1);
    close(fd);
    if (n <= 0) return false;
    out[n] = 0;
    char* nl = strchr(out, '\n');
    if (nl) *nl = 0;
    return true;
}

static bool IsUnityMainThread() {
    char n[32];
    return ReadThreadName(n, sizeof(n)) && strcmp(n, "UnityMain") == 0;
}

/* 对象指针判定：优先用托管堆白名单；真机上 il2cpp 堆可能落在
 * [anon:scudo:*]/[anon:memfd:*] 等被 IsManagedObjectPtr 排除的映射名里，
 * 那会让所有 getter 返回值被判否 ⇒ 功能全静默失效。这里对**游戏 getter
 * 直接返回的指针**补一层「用户态可读映射」兜底；空指针/低地址仍拒绝。 */
static bool IsObj(void* p) {
    if (!p) return false;
    if (Il2Cpp::IsManagedObjectPtr(p)) return true;
    return Il2Cpp::IsReadableRange((uintptr_t)p, 16);
}

static void* UnboxRaw(void* boxed) {
    if (!boxed) return nullptr;
    if (g_unbox) return g_unbox(boxed);
    return (char*)boxed + 16;   /* 旧版兜底；真机优先走 il2cpp_object_unbox */
}

static bool UnboxBool(void* boxed, bool& out) {
    out = false;
    void* p = UnboxRaw(boxed);
    if (!p) return false;
    uint8_t v = 0;
    memcpy(&v, p, 1);
    out = (v != 0);
    return true;
}

static bool UnboxI32(void* boxed, int32_t& out) {
    out = 0;
    void* p = UnboxRaw(boxed);
    if (!p) return false;
    memcpy(&out, p, 4);
    return true;
}

static bool UnboxF32(void* boxed, float& out) {
    out = 0.0f;
    void* p = UnboxRaw(boxed);
    if (!p) return false;
    memcpy(&out, p, 4);
    return true;
}

static void* Invoke(void* mi, void* obj, void** args, const char* what) {
    if (!mi || !A().runtime_invoke) return nullptr;
    void* exc = nullptr;
    void* r = A().runtime_invoke(mi, obj, args, &exc);
    if (exc) {
        const char* cn = A().ClassName(exc);
        LB_LOGW("invoke %s exception class=%s", what ? what : "?", cn ? cn : "?");
        return nullptr;
    }
    return r;
}

static bool InvokeVoid(void* mi, void* obj, void** args, const char* what) {
    if (!mi || !A().runtime_invoke) return false;
    void* exc = nullptr;
    A().runtime_invoke(mi, obj, args, &exc);
    if (exc) {
        const char* cn = A().ClassName(exc);
        LB_LOGW("invoke %s exception class=%s", what ? what : "?", cn ? cn : "?");
        return false;
    }
    return true;
}

static bool InvokeI32(void* mi, void* obj, void** args, int32_t& out, const char* what) {
    void* r = Invoke(mi, obj, args, what);
    return r && UnboxI32(r, out);
}

static bool InvokeF32(void* mi, void* obj, void** args, float& out, const char* what) {
    void* r = Invoke(mi, obj, args, what);
    return r && UnboxF32(r, out);
}

static bool InvokeBool(void* mi, void* obj, void** args, bool& out, const char* what) {
    void* r = Invoke(mi, obj, args, what);
    return r && UnboxBool(r, out);
}

/* ---------------- 类/方法/字段解析 ---------------- */
struct Syms {
    void* cMono = nullptr, *cAbility = nullptr, *cMotion = nullptr, *cSkill = nullptr;
    void* cCompTime = nullptr;
    void* cGM = nullptr, *cTime = nullptr, *cExt = nullptr;
    void* cProp = nullptr, *cNum = nullptr, *cEmpty = nullptr;

    void* mMonoInstance = nullptr, *mMainEntity = nullptr;
    void* mStartWorld = nullptr, *mRunning = nullptr;
    void* mGetTimeSystem = nullptr;
    void* mGetAbility = nullptr, *mGetMotion = nullptr;
    void* mGetCompTime = nullptr, *mGetCamScale = nullptr;

    void* mGetHP = nullptr, *mGetMaxHP = nullptr, *mSetHP = nullptr;
    void* mGetUlt = nullptr, *mSetUlt = nullptr;
    void* mModNorm = nullptr, *mModSpec = nullptr;
    void* mGetMaxNorm = nullptr, *mGetMaxSpec = nullptr;
    void* mGetEnergy = nullptr, *mGetSpecialEnergy = nullptr;

    void* mGetProperty = nullptr, *mGetPropValue = nullptr, *mPushSub = nullptr, *mPopSub = nullptr;

    void* mGetJump = nullptr, *mSetJump = nullptr;
    void* mGetMaxCount = nullptr, *mGetNowCount = nullptr, *mGetNowCd = nullptr;
    void* mSetCd = nullptr, *mSetCount = nullptr;

    void* mGetDebugSpeed = nullptr, *mSetDebugSpeed = nullptr, *mDebugSpeed = nullptr;
    void* mForceSpeed = nullptr;
    void* mProviderSetValue = nullptr;

    void* fPool = nullptr, *fConst = nullptr, *fEmptyDefault = nullptr;
    void* fSkills = nullptr, *fPropAdd = nullptr;
    void* fDebugSpeed = nullptr;
    void* fFixedSpeed = nullptr;
    int   offSkills = -1, offPropAdd = -1, offFixedSpeed = -1;

    bool ready = false;
};

static Syms S;
static void* g_actImage = nullptr;
static void* g_localImage = nullptr;
static long long g_lastResolveTry = 0;
static int g_resolveFails = 0;

typedef const char* (*ImageNameFn)(void*);
static ImageNameFn g_imgName = nullptr;

static void* FindImageByName(const char* prefix) {
    if (!g_imgName) g_imgName = (ImageNameFn)Il2Cpp::ResolveExport("il2cpp_image_get_name");
    if (!g_imgName || !A().domain_get) return nullptr;
    size_t n = 0;
    void** asms = A().Assemblies(&n);
    for (size_t i = 0; asms && i < n; i++) {
        void* img = A().ImageOf(asms[i]);
        if (!img) continue;
        const char* nm = g_imgName(img);
        if (nm && strncmp(nm, prefix, strlen(prefix)) == 0) return img;
    }
    return nullptr;
}

static void* OpenActImageFresh() {
    void* d = A().domain_get ? A().domain_get() : nullptr;
    void* asmAct = (d && A().domain_assembly_open) ? A().domain_assembly_open(d, "Assembly-ACT") : nullptr;
    if (!asmAct && d && A().domain_assembly_open)
        asmAct = A().domain_assembly_open(d, "Assembly-ACT.dll");
    void* img = asmAct ? A().ImageOf(asmAct) : nullptr;
    return img;
}

static void* FindActImage() {
    if (g_actImage) return g_actImage;
    void* img = OpenActImageFresh();
    if (img) { g_actImage = img; LB_LOGI("Assembly-ACT image=%p", img); }
    return img;
}

static void* FindLocalImage() {
    if (g_localImage) return g_localImage;
    void* d = A().domain_get ? A().domain_get() : nullptr;
    void* asmLocal = (d && A().domain_assembly_open) ? A().domain_assembly_open(d, "Assembly-LocalLoader") : nullptr;
    if (!asmLocal && d && A().domain_assembly_open)
        asmLocal = A().domain_assembly_open(d, "Assembly-LocalLoader.dll");
    void* img = asmLocal ? A().ImageOf(asmLocal) : nullptr;
    if (!img) img = FindImageByName("Assembly-LocalLoader");
    if (img) { g_localImage = img; LB_LOGI("Assembly-LocalLoader image=%p (AOT anchor source)", img); }
    return img;
}

static void* ActClass(const char* ns, const char* name) {
    void* img = FindActImage();
    return img ? A().ClassFromName(img, ns, name) : nullptr;
}

static void* LocalClass(const char* ns, const char* name) {
    void* img = FindLocalImage();
    return img ? A().ClassFromName(img, ns, name) : nullptr;
}

/* 可选锚点只用精确名查：热更类的 class_get_methods 迭代在 1.1.4 上会崩
 *（tombstone_22：后台线程 libil2cpp +0x4fa25c0 / +0x53fe5bc）。查不到就放弃。 */
static void* GetMethodStrict(void* klass, const char* name, int argc) {
    if (!klass || !name || !A().class_method) return nullptr;
    return A().class_method(klass, name, argc);
}

static bool Resolve() {
    if (S.ready) return true;
    long long now = NowMs();
    if (now - g_lastResolveTry < 500) return false;
    g_lastResolveTry = now;

    if (!FindActImage()) {
        g_resolveFails++;
        if (g_resolveFails <= 3 || (g_resolveFails % 20) == 0)
            LB_LOGW("resolve pending: Assembly-ACT image not loaded");
        return false;
    }

    S.cMono    = ActClass("ACT.Battle", "MonoECS");
    S.cAbility = ActClass("ACT.Battle", "CompAbility");
    S.cMotion  = ActClass("ACT.Battle", "CompMotion");
    S.cCompTime = ActClass("ACT.Battle", "CompTime");
    S.cSkill   = ActClass("ACT.Battle", "Skill");
    S.cGM      = ActClass("ACT", "GameManager");
    S.cTime    = ActClass("ACT.Battle", "SystemTime");
    S.cExt     = ActClass("Bamboo.ECS", "Entity_Extensions");
    S.cProp    = ActClass("ACT.Core", "Property");
    S.cNum     = ActClass("ACT.Core", "NumberPropertyProvider");
    S.cEmpty   = ActClass("ACT.Core", "EmptyProperty");

    S.mMonoInstance = GetMethodStrict(S.cMono, "get_instance", 0);
    S.mMainEntity = GetMethodStrict(S.cMono, "get_mainEntity", 0);
    S.mStartWorld = GetMethodStrict(S.cMono, "get_isStartWorld", 0);
    S.mRunning    = GetMethodStrict(S.cMono, "get_running", 0);

    S.mGetAbility = GetMethodStrict(S.cExt, "GetCompAbility", 1);
    S.mGetMotion  = GetMethodStrict(S.cExt, "GetCompMotion", 1);
    S.mGetCompTime = GetMethodStrict(S.cExt, "GetCompTime", 1);
    S.mGetCamScale = GetMethodStrict(S.cCompTime, "get_cameraScale", 0);

    S.mGetHP      = GetMethodStrict(S.cAbility, "get_hp", 0);
    S.mGetMaxHP   = GetMethodStrict(S.cAbility, "get_maxHP", 0);
    S.mSetHP      = GetMethodStrict(S.cAbility, "ServerSetHP", 1);
    S.mGetUlt     = GetMethodStrict(S.cAbility, "get_CurrentUltimateSkillValue", 0);
    S.mSetUlt     = GetMethodStrict(S.cAbility, "set_CurrentUltimateSkillValue", 1);
    S.mModNorm    = GetMethodStrict(S.cAbility, "ModifyNormalEnergy", 1);
    S.mModSpec    = GetMethodStrict(S.cAbility, "ModifySpecialEnergy", 1);
    S.mGetMaxNorm = GetMethodStrict(S.cAbility, "get_MaxNormalEnergy", 0);
    S.mGetMaxSpec = GetMethodStrict(S.cAbility, "get_MaxSpecialEnergy", 0);
    S.mGetEnergy  = GetMethodStrict(S.cAbility, "get_EnergyValue", 0);
    S.mGetSpecialEnergy = GetMethodStrict(S.cAbility, "get_SpecialEnergyValue", 0);
    S.mGetProperty = GetMethodStrict(S.cAbility, "GetProperty", 1);

    S.mGetTimeSystem = GetMethodStrict(S.cGM, "get_timeSystem", 0);
    S.mGetDebugSpeed = GetMethodStrict(S.cTime, "get_debugSpeed", 0);
    S.mSetDebugSpeed = GetMethodStrict(S.cTime, "set_debugSpeed", 1);
    S.mDebugSpeed    = GetMethodStrict(S.cTime, "DebugChangeSpeed", 1);
    S.mForceSpeed    = GetMethodStrict(S.cTime, "ForceChangeGlobalSpeed", 1);
    S.fDebugSpeed    = A().class_get_field ? A().class_get_field(S.cTime, "<debugSpeed>k__BackingField") : nullptr;

    S.mGetJump = GetMethodStrict(S.cMotion, "get_JumpInAirCount", 0);
    S.mSetJump = GetMethodStrict(S.cMotion, "set_JumpInAirCount", 1);

    S.mGetMaxCount = GetMethodStrict(S.cSkill, "get_MaxCount", 0);
    S.mGetNowCount = GetMethodStrict(S.cSkill, "get_NowCount", 0);
    S.mGetNowCd    = GetMethodStrict(S.cSkill, "get_NowCd", 0);
    S.mSetCd       = GetMethodStrict(S.cSkill, "SetSkillCd", 2);
    S.mSetCount    = GetMethodStrict(S.cSkill, "SetSkillCount", 1);

    S.mGetPropValue   = GetMethodStrict(S.cProp, "get_value", 0);
    S.mPushSub        = GetMethodStrict(S.cProp, "PushSubValue", 3);
    S.mPopSub         = GetMethodStrict(S.cProp, "PopSubValue", 3);
    S.mProviderSetValue = GetMethodStrict(S.cNum, "SetValue", 1);

    S.fPool = A().class_get_field ? A().class_get_field(S.cNum, "s_Pool") : nullptr;
    S.fConst = A().class_get_field ? A().class_get_field(S.cNum, "constValue") : nullptr;
    S.fEmptyDefault = A().class_get_field ? A().class_get_field(S.cEmpty, "s_Default") : nullptr;
    S.fSkills = A().class_get_field ? A().class_get_field(S.cMotion, "skills") : nullptr;
    S.fPropAdd = A().class_get_field ? A().class_get_field(S.cProp, "m_Add") : nullptr;
    S.fFixedSpeed = A().class_get_field ? A().class_get_field(S.cCompTime, "fixedSpeed") : nullptr;
    /* DHE 类禁止 il2cpp_field_get_value/set_value（r36：field_set 在 <debugSpeed>
     * 上真实 SIGSEGV）。读引用字段改用 field_get_offset + 直接读对象内存。 */
    if (A().field_offset) {
        if (S.fSkills)  S.offSkills  = (int)A().field_offset(S.fSkills);
        if (S.fPropAdd) S.offPropAdd = (int)A().field_offset(S.fPropAdd);
        if (S.fFixedSpeed) S.offFixedSpeed = (int)A().field_offset(S.fFixedSpeed);
    }

    if (!S.cMono || !S.mMonoInstance || !S.mMainEntity ||
        !S.cExt || !S.mGetAbility || !S.mGetMotion || !S.cAbility) {
        g_resolveFails++;
        if (g_resolveFails <= 6 || (g_resolveFails % 20) == 0) {
            LB_LOGW("resolve incomplete: mono=%p inst=%p main=%p ext=%p ab=%p",
                    S.cMono, S.mMonoInstance, S.mMainEntity, S.cExt, S.mGetAbility);
        }
        return false;
    }

    S.ready = true;
    LB_LOGI("resolve OK mono=%p ability=%p motion=%p skill=%p gm=%p time=%p prop=%p num=%p",
            S.cMono, S.cAbility, S.cMotion, S.cSkill, S.cGM, S.cTime, S.cProp, S.cNum);
    LB_LOGI("feature api: hp=%p/%p/%p spd=%p/%p/%p/%p force=%p dmg=%p/%p/%p/%p sk=%p/%p jp=%p/%p",
            S.mGetHP, S.mGetMaxHP, S.mSetHP,
            S.mGetTimeSystem, S.mGetDebugSpeed, S.mSetDebugSpeed, S.mDebugSpeed,
            S.mForceSpeed,
            S.mGetProperty, S.mGetPropValue, S.mPushSub, S.mProviderSetValue,
            S.mSetUlt, S.mSetCount, S.mGetJump, S.mSetJump);
    return true;
}

static bool Attach() {
    if (!A().thread_attach || !A().domain_get) return true;
    void* d = A().domain_get();
    if (!d) return false;
    return A().thread_attach(d) != nullptr;
}

/* ---------------- 玩家实体（只在 UnityMain） ---------------- */
static bool ReadBoolProp(void* mi, void* obj, bool& out, const char* what) {
    return mi && InvokeBool(mi, obj, nullptr, out, what);
}

static bool GetPlayer(void*& ability, void*& motion, void*& mono) {
    ability = nullptr;
    motion = nullptr;
    mono = nullptr;

    mono = Invoke(S.mMonoInstance, nullptr, nullptr, "MonoECS.get_instance");
    if (!IsObj(mono)) return false;

    bool start = false;
    if (S.mStartWorld && !ReadBoolProp(S.mStartWorld, mono, start, "MonoECS.isStartWorld"))
        return false;
    if (!start) return false;

    if (S.mRunning) {
        bool running = false;
        if (ReadBoolProp(S.mRunning, mono, running, "MonoECS.running") && !running)
            return false;
    }

    void* ent = Invoke(S.mMainEntity, mono, nullptr, "MonoECS.mainEntity");
    if (!ent) return false;

    void* entData = UnboxRaw(ent);
    if (!entData) return false;

    void* args[1] = { entData };
    ability = Invoke(S.mGetAbility, nullptr, args, "Entity.GetCompAbility");
    motion  = Invoke(S.mGetMotion,  nullptr, args, "Entity.GetCompMotion");
    if (!IsObj(ability)) ability = nullptr;
    if (!IsObj(motion))  motion = nullptr;
    return ability || motion;
}

/* ---------------- ② 全局变速 ---------------- */
static void* g_time = nullptr;
static int g_appliedSpeed = 1;
static int g_speedLogs = 0;
static int g_speedDbg = 0;

static void ApplySpeed(float want) {
    if (want < 1.0f) want = 1.0f;
    if (want > 10.0f) want = 10.0f;
    if (!S.mGetTimeSystem) return;
    if (!S.mGetDebugSpeed && !S.mSetDebugSpeed && !S.mDebugSpeed) return;
    if (g_speedDbg < 8) {
        g_speedDbg++;
        LB_LOGI("speed call want=%.1f api[time=%p get=%p setter=%p set=%p force=%p]",
                want, S.mGetTimeSystem, S.mGetDebugSpeed, S.mSetDebugSpeed,
                S.mDebugSpeed, S.mForceSpeed);
    }

    if (!IsObj(g_time)) {
        g_time = Invoke(S.mGetTimeSystem, nullptr, nullptr, "GameManager.timeSystem");
        if (!IsObj(g_time)) {
            if (g_speedDbg < 8) { g_speedDbg++; LB_LOGW("speed: timeSystem null"); }
            return;
        }
    }

    float cur = 1.0f;
    bool have = InvokeF32(S.mGetDebugSpeed, g_time, nullptr, cur, "SystemTime.debugSpeed");
    if (g_speedDbg < 8) {
        g_speedDbg++;
        LB_LOGI("speed cur=%.2f have=%d (want=%.1f)", cur, (int)have, want);
    }
    if (have && fabsf(cur - want) < 0.01f) {
        g_appliedSpeed = (int)(want + 0.5f);
        return;
    }

    /* 静态依据（1.1.4 Assembly-ACT）：
     *   SystemTime.FixedUpdate: timeScaled += fixedDeltaTime * globalSpeed
     *   globalSpeed = globalTimer.speed * debugSpeed
     *   CompTime.CalculateSpeed(): fixedSpeed = logicScale * cameraScale
     *   cameraScale 只在 ApplyGlobalSpeed()（遍历 CompTime）和 InitializeEntity() 写入。
     * 所以只写 debugSpeed 不会改变 cameraScale，实测 tick spd 仍为 1.00。
     *
     * 安全生效链：
     *   ① 调私有 setter set_debugSpeed(want)（托管路径，走解释器，和 get_hp 同一套）
     *      —— **禁止** il2cpp_field_set_value 直写 DHE 字段：r36 实测紧接
     *      field_set 后发生真实 SIGSEGV（code=1 SEGV_MAPERR addr=0x8）。
     *   ② ForceChangeGlobalSpeed(1)：只置 globalTimer.speed=1 + m_IsForceChange
     *   ③ 游戏自己的 SystemTime.FixedUpdate 看到 lastFrameChanged → ApplyGlobalSpeed
     *      （在 FixedUpdate 内遍历，和游戏正常改相机速度同一时点，避开 r29 从
     *      Update 里直接 ApplyGlobalSpeed 的 SIGSEGV）
     * set_debugSpeed 缺失时才退回 DebugChangeSpeed（官方立即生效入口）。 */
    bool wroteField = false;
    if (S.mSetDebugSpeed) {
        float v = want;
        void* a[1] = { &v };
        wroteField = InvokeVoid(S.mSetDebugSpeed, g_time, a, "SystemTime.set_debugSpeed");
    } else if (g_speedLogs < 2) {
        g_speedLogs++;
        LB_LOGW("speed: set_debugSpeed missing (field=%p, raw field_set disabled)",
                S.fDebugSpeed);
    }

    bool triggered = false;
    const char* via = "none";
    if (S.mForceSpeed) {
        float one = 1.0f;
        void* a[1] = { &one };
        triggered = InvokeVoid(S.mForceSpeed, g_time, a, "SystemTime.ForceChangeGlobalSpeed");
        via = "ForceChangeGlobalSpeed(1)";
    }
    if (!triggered && S.mDebugSpeed) {
        float v = want;
        void* a[1] = { &v };
        triggered = InvokeVoid(S.mDebugSpeed, g_time, a, "SystemTime.DebugChangeSpeed");
        via = "DebugChangeSpeed";
    }

    if (wroteField || triggered) {
        g_appliedSpeed = (int)(want + 0.5f);
        if (g_speedLogs < 6) {
            g_speedLogs++;
            LB_LOGI("speed -> %.1fx via %s (field=%d force=%p time=%p)",
                    want, via, (int)wroteField, S.mForceSpeed, g_time);
        }
    } else if (g_speedLogs < 2) {
        g_speedLogs++;
        LB_LOGW("speed: no write path available");
    }
}

/* ---------------- ① 自定义血量 ---------------- */
static void ApplyHP(void* ability, int hpValue) {
    if (!IsObj(ability) || hpValue <= 0) return;
    if (!S.mGetHP || !S.mGetMaxHP || !S.mSetHP) return;

    int32_t hp = 0, mx = 0;
    if (!InvokeI32(S.mGetHP, ability, nullptr, hp, "CompAbility.hp")) return;
    if (!InvokeI32(S.mGetMaxHP, ability, nullptr, mx, "CompAbility.maxHP")) mx = INT_MAX;

    int target = hpValue;
    if (mx > 0 && target > mx) target = mx;
    if (target < 1) target = 1;
    if (hp == target) return;

    int32_t arg = target;
    void* args[1] = { &arg };
    if (InvokeVoid(S.mSetHP, ability, args, "CompAbility.ServerSetHP"))
        LB_LOGI("hp %d/%d -> %d", hp, mx, target);
}

/* ---------------- ⑤ 无限跳跃 ---------------- */
static int g_jumpLogs = 0;

static void ApplyJump(void* motion) {
    if (!IsObj(motion) || !S.mGetJump || !S.mSetJump) return;
    int32_t cur = 0;
    if (!InvokeI32(S.mGetJump, motion, nullptr, cur, "CompMotion.JumpInAirCount")) return;
    if (cur == 99) return;
    int32_t arg = 99;
    void* args[1] = { &arg };
    if (InvokeVoid(S.mSetJump, motion, args, "CompMotion.set_JumpInAirCount") &&
        (g_jumpLogs < 5 || (g_jumpLogs % 200) == 0))
        LB_LOGI("jump %d -> 99", cur);
    g_jumpLogs++;
}

/* ---------------- ④ 无限技能 ---------------- */
static int g_skillLogs = 0;

static void ApplySkills(void* ability, void* motion) {
    if (IsObj(ability)) {
        if (S.mSetUlt) {
            float v = 3.4028235e38f;
            void* a[1] = { &v };
            InvokeVoid(S.mSetUlt, ability, a, "set_CurrentUltimateSkillValue");
        }
        /* 静态依据（CompAbility 1.1.4）：
         *   ModifyNormalEnergy(float value) -> SetNormalEnergy(value)
         *   SetNormalEnergy 内部是 Clamp(value,0,MaxNormalEnergy) 后 **赋值**；
         *   ModifySpecialEnergy / SetSpecialEnergy 同理。
         * 所以这里必须传「目标值 = 最大值」，不能传 max-cur（旧实现把能量设成差值）。 */
        if (S.mGetMaxNorm && S.mGetEnergy && S.mModNorm) {
            float mx = 0.0f, cur = 0.0f;
            if (InvokeF32(S.mGetMaxNorm, ability, nullptr, mx, "CompAbility.MaxNormalEnergy") &&
                InvokeF32(S.mGetEnergy, ability, nullptr, cur, "CompAbility.EnergyValue") &&
                mx > 0.0f && cur < mx - 0.01f) {
                float set = mx;
                void* a[1] = { &set };
                InvokeVoid(S.mModNorm, ability, a, "CompAbility.ModifyNormalEnergy");
            }
        }
        if (S.mGetMaxSpec && S.mGetSpecialEnergy && S.mModSpec) {
            float mx = 0.0f, cur = 0.0f;
            if (InvokeF32(S.mGetMaxSpec, ability, nullptr, mx, "CompAbility.MaxSpecialEnergy") &&
                InvokeF32(S.mGetSpecialEnergy, ability, nullptr, cur, "CompAbility.SpecialEnergyValue") &&
                mx > 0.0f && cur < mx - 0.01f) {
                float set = mx;
                void* a[1] = { &set };
                InvokeVoid(S.mModSpec, ability, a, "CompAbility.ModifySpecialEnergy");
            }
        }
    }

    if (!IsObj(motion) || (!S.fSkills && S.offSkills <= 0) ||
        !S.mGetMaxCount || !S.mGetNowCount || !S.mGetNowCd ||
        !S.mSetCd || !S.mSetCount)
        return;

    void* list = nullptr;
    if (S.offSkills > 0 && S.offSkills < 0x10000 &&
        Il2Cpp::IsReadableRange((uintptr_t)motion + S.offSkills, sizeof(void*))) {
        memcpy(&list, (char*)motion + S.offSkills, sizeof(void*));
    } else if (S.fSkills && g_fget) {
        g_fget(S.fSkills, motion, &list);
    }
    if (!IsObj(list)) return;

    void* listCls = A().object_class ? A().object_class(list) : nullptr;
    if (!listCls) return;

    static void* sCls = nullptr, *sCount = nullptr, *sItem = nullptr;
    if (listCls != sCls) {
        sCls = listCls;
        sCount = GetMethodStrict(listCls, "get_Count", 0);
        sItem  = GetMethodStrict(listCls, "get_Item", 1);
    }
    if (!sCount || !sItem) return;

    int32_t count = 0;
    if (!InvokeI32(sCount, list, nullptr, count, "List<Skill>.Count")) return;
    if (count <= 0 || count > 256) return;
    if (g_skillLogs < 3) {
        g_skillLogs++;
        LB_LOGI("skills count=%d", count);
    }

    for (int i = 0; i < count; i++) {
        int32_t idx = i;
        void* a1[1] = { &idx };
        void* sk = Invoke(sItem, list, a1, "List<Skill>.get_Item");
        if (!IsObj(sk)) continue;

        int32_t mxCount = 0, nowCount = 0;
        float nowCd = 0.0f;
        bool haveMx = InvokeI32(S.mGetMaxCount, sk, nullptr, mxCount, "Skill.MaxCount");
        bool haveNow = InvokeI32(S.mGetNowCount, sk, nullptr, nowCount, "Skill.NowCount");
        bool haveCd = InvokeF32(S.mGetNowCd, sk, nullptr, nowCd, "Skill.NowCd");

        if (haveCd && nowCd > 0.0f) {
            float cd = 0.0f;
            uint8_t exceeds = 0;
            void* a2[2] = { &cd, &exceeds };
            if (InvokeVoid(S.mSetCd, sk, a2, "Skill.SetSkillCd(0)") && g_skillLogs < 12) {
                g_skillLogs++;
                LB_LOGI("skill[%d] cd %.2f -> 0", i, nowCd);
            }
        }
        if (haveMx && haveNow && mxCount > 0 && nowCount < mxCount) {
            void* a[1] = { &mxCount };
            if (InvokeVoid(S.mSetCount, sk, a, "Skill.SetSkillCount(max)") && g_skillLogs < 12) {
                g_skillLogs++;
                LB_LOGI("skill[%d] count %d -> %d", i, nowCount, mxCount);
            }
        }
    }
}

/* ---------------- ③ 伤害倍率 ---------------- */
static void* g_pool = nullptr;
static void* g_poolCls = nullptr;
static void* g_poolGet = nullptr;
static void* g_provider = nullptr;
static void* g_dmgAbility = nullptr;
static void* g_dmgProp = nullptr;
static bool  g_providerAdded = false;
static float g_providerValue = 0.0f;
static int   g_damageApplied = -1;
static int   g_dmgLogs = 0;

static void* NewProvider() {
    if (!S.fPool) return nullptr;
    if (!g_pool) {
        if (!A().field_static_get) return nullptr;
        A().field_static_get(S.fPool, &g_pool);
    }
    if (!IsObj(g_pool)) return nullptr;
    void* cls = A().object_class ? A().object_class(g_pool) : nullptr;
    if (!cls) return nullptr;
    if (cls != g_poolCls) {
        g_poolCls = cls;
        g_poolGet = GetMethodStrict(cls, "Get", 0);
    }
    if (!g_poolGet) return nullptr;
    void* p = Invoke(g_poolGet, g_pool, nullptr, "ObjectPool<NumberPropertyProvider>.Get");
    return IsObj(p) ? p : nullptr;
}

static void* GetDamageProp(void* ability) {
    if (!IsObj(ability) || !S.mGetProperty) return nullptr;
    uint32_t id = 44;
    void* args[1] = { &id };
    void* p = Invoke(S.mGetProperty, ability, args, "CompAbility.GetProperty(44)");
    if (!IsObj(p)) return nullptr;

    if (S.fEmptyDefault && A().field_static_get) {
        void* def = nullptr;
        A().field_static_get(S.fEmptyDefault, &def);
        if (def && p == def) {
            if (g_dmgLogs < 2) { g_dmgLogs++; LB_LOGW("property 44 missing -> EmptyProperty, damage disabled"); }
            return nullptr;
        }
    }
    const char* cn = A().ClassName(p);
    if (cn && strcmp(cn, "EmptyProperty") == 0) return nullptr;
    return p;
}

static void ApplyDamage(void* ability, int mult) {
    if (!IsObj(ability)) return;
    void* prop = GetDamageProp(ability);
    if (!prop) return;

    const bool abilityChanged = (ability != g_dmgAbility || prop != g_dmgProp);
    if (abilityChanged) {
        g_dmgAbility = ability;
        g_dmgProp = prop;
        g_provider = nullptr;          /* 旧 provider 可能已被游戏 Reset/回收，丢弃 */
        g_providerAdded = false;
        g_providerValue = 0.0f;
        g_damageApplied = -1;
    }

    /* 关闭：把我们的 provider 从属性 44 的 Add 链上摘掉。用官方 PopSubValue，
     * 不读 m_Add（DHE 字段直读有风险）。 */
    if (mult <= 1) {
        if (g_providerAdded && g_provider && S.mPopSub) {
            int32_t sub = 1;
            uint8_t needCal = 1;
            void* a[3] = { &sub, g_provider, &needCal };
            InvokeVoid(S.mPopSub, prop, a, "Property.PopSubValue(off)");
        }
        g_provider = nullptr;
        g_providerAdded = false;
        g_providerValue = 0.0f;
        g_damageApplied = 1;
        return;
    }

    if (!S.mGetPropValue) return;
    float cur = 0.0f;
    if (!InvokeF32(S.mGetPropValue, prop, nullptr, cur, "Property.value")) return;

    /* 当前值已包含我们上一轮注入的 add；baseline = 当前值 - 我方 add。
     * 目标：总倍率从 (1+baseline) 变成 (1+baseline)*mult。 */
    float base = abilityChanged ? cur : (cur - g_providerValue);
    if (base < -1.0f) base = 0.0f;
    float desired = (1.0f + base) * (float)(mult - 1);

    if (!abilityChanged && g_providerAdded && g_provider &&
        fabsf(desired - g_providerValue) <= 0.001f && mult == g_damageApplied)
        return;

    /* 换值=先 Pop 旧 provider 再 Push 新 provider（全程走官方方法）。 */
    if (g_providerAdded && g_provider && S.mPopSub) {
        int32_t sub = 1;
        uint8_t needCal = 1;
        void* a[3] = { &sub, g_provider, &needCal };
        InvokeVoid(S.mPopSub, prop, a, "Property.PopSubValue(old)");
    }
    g_provider = nullptr;
    g_providerAdded = false;
    g_providerValue = 0.0f;

    void* np = NewProvider();
    if (!np) { if (g_dmgLogs < 2) { g_dmgLogs++; LB_LOGW("damage: NewProvider failed"); } return; }
    if (!S.mProviderSetValue || !S.mPushSub) return;

    float arg = desired;
    void* a1[1] = { &arg };
    if (!InvokeVoid(S.mProviderSetValue, np, a1, "NumberPropertyProvider.SetValue")) return;

    int32_t sub = 1;                   /* ACT.Core.PropertySub.Add */
    uint8_t needCal = 1;
    void* a3[3] = { &sub, np, &needCal };
    if (!InvokeVoid(S.mPushSub, prop, a3, "Property.PushSubValue(Add)")) return;

    g_provider = np;
    g_providerAdded = true;
    g_providerValue = desired;
    g_damageApplied = mult;

    if (g_dmgLogs < 8) {
        g_dmgLogs++;
        LB_LOGI("damage mult=%d base=%.3f add=%.3f value=%.3f (pop+push)",
                mult, base, desired, base + desired);
    }
}

/* ---------------- 主 tick ---------------- */
static std::atomic<long long> g_lastTickMs{0};
static std::atomic<uint32_t> g_hookHits{0};

static void TickNow() {
    if (!IsUnityMainThread()) {
        static std::atomic<int> skipped{0};
        int n = skipped.fetch_add(1, std::memory_order_relaxed);
        if (n < 3) {
            char tn[32];
            ReadThreadName(tn, sizeof(tn));
            LB_LOGW("tick skipped: off-main thread=%s", tn);
        }
        return;
    }

    if (!A().ready) {
        if (!A().Load()) return;
    }
    InitExports();

    static thread_local bool tlsAttached = false;
    if (!tlsAttached) {
        tlsAttached = Attach();
        LB_LOGI("UnityMain il2cpp attach=%d", (int)tlsAttached);
    }
    if (!tlsAttached) return;
    if (!Resolve()) return;

    bool f[LVMENG_FEAT_COUNT] = { false };
    int  v[LVMENG_FEAT_COUNT] = { 0 };
    Lvmeng_GetState(f, v);

    bool any = f[LVMENG_FEAT_HP] || f[LVMENG_FEAT_SPD] || f[LVMENG_FEAT_DMG] ||
               f[LVMENG_FEAT_SKILL] || f[LVMENG_FEAT_JUMP];

    /* 空闲短路：功能全关且没有需要回滚的写入时，不碰任何游戏对象。
     * 登录/加载界面（mainEntity 无效）阶段的每次 tick 都只走到这里；这样
     * 「功能全关也闪退」不会由本执行层引起，也能把崩溃归因到具体功能。 */
    bool needWork = any || g_appliedSpeed != 1 || g_damageApplied > 1;
    if (!needWork) {
        static bool idleLogged = false;
        if (!idleLogged) {
            idleLogged = true;
            LB_LOGI("features all off; battle tick idle (no game calls)");
        }
        return;
    }

    void* ability = nullptr, *motion = nullptr, *mono = nullptr;
    bool hasPlayer = GetPlayer(ability, motion, mono);

    /* 战斗实体连续有效 1s 后再执行：避开进战斗/切场景的首帧。 */
    static long long playerSince = 0;
    static void* lastAbility = nullptr;
    if (!hasPlayer) {
        playerSince = 0;
        lastAbility = nullptr;
        /* 世界销毁/切场景：SystemTime 会随 ECSManager 重建，旧指针必须丢弃，
         * 否则下一场战斗可能对已回收对象写字段（悬空指针）。 */
        g_time = nullptr;
        g_appliedSpeed = 1;
        return;
    }
    if (ability && ability != lastAbility) {
        lastAbility = ability;
        g_time = nullptr;              /* 新战斗实体 → 重新取 timeSystem */
        g_appliedSpeed = 1;
    }
    long long tnow = NowMs();
    if (playerSince == 0) {
        playerSince = tnow;
        static int playerLogs = 0;
        if (playerLogs++ < 10)
            LB_LOGI("player ready: ability=%p motion=%p (features armed after 1s)", ability, motion);
    }
    if (tnow - playerSince < 1000) return;

    if (!any) {
        if (g_appliedSpeed != 1) ApplySpeed(1.0f);
        return;
    }

    static bool probeDone = false;
    if (!probeDone) {
        probeDone = true;
        void* st = S.mGetTimeSystem ? Invoke(S.mGetTimeSystem, nullptr, nullptr, "probe.timeSystem") : nullptr;
        void* dp = GetDamageProp(ability);
        LB_LOGI("features armed: ability=%p motion=%p time=%p damageProp=%p skillsField=%p pool=%p debugSpeedField=%p "
                "enable[hp=%d spd=%d dmg=%d sk=%d jp=%d] ui[hp=%d spd=%d dmg=%d]",
                ability, motion, st, dp, S.fSkills, S.fPool, S.fDebugSpeed,
                (int)f[LVMENG_FEAT_HP], (int)f[LVMENG_FEAT_SPD], (int)f[LVMENG_FEAT_DMG],
                (int)f[LVMENG_FEAT_SKILL], (int)f[LVMENG_FEAT_JUMP],
                v[LVMENG_FEAT_HP], v[LVMENG_FEAT_SPD], v[LVMENG_FEAT_DMG]);

        /* 一次性读数：给出五项功能在执行前的真实基线，供 L2 对照。 */
        int32_t hp0 = 0, mx0 = 0, jp0 = 0;
        float spd0 = 0.0f, p440 = 0.0f, ult0 = 0.0f, en0 = 0.0f, sen0 = 0.0f;
        if (ability && S.mGetHP)    InvokeI32(S.mGetHP, ability, nullptr, hp0, "probe.hp");
        if (ability && S.mGetMaxHP) InvokeI32(S.mGetMaxHP, ability, nullptr, mx0, "probe.maxHP");
        if (ability && S.mGetUlt)   InvokeF32(S.mGetUlt, ability, nullptr, ult0, "probe.ult");
        if (ability && S.mGetEnergy) InvokeF32(S.mGetEnergy, ability, nullptr, en0, "probe.energy");
        if (ability && S.mGetSpecialEnergy) InvokeF32(S.mGetSpecialEnergy, ability, nullptr, sen0, "probe.specialEnergy");
        if (dp && S.mGetPropValue)  InvokeF32(S.mGetPropValue, dp, nullptr, p440, "probe.prop44");
        if (motion && S.mGetJump)   InvokeI32(S.mGetJump, motion, nullptr, jp0, "probe.jump");
        if (IsObj(st) && S.mGetDebugSpeed) InvokeF32(S.mGetDebugSpeed, st, nullptr, spd0, "probe.debugSpeed");
        LB_LOGI("battle baseline: hp=%d/%d spd=%.2f prop44=%.3f ult=%.2f energy=%.2f special=%.2f jump=%d",
                hp0, mx0, spd0, p440, ult0, en0, sen0, jp0);
    }

    if (f[LVMENG_FEAT_SPD])
        ApplySpeed((float)v[LVMENG_FEAT_SPD]);
    else if (g_appliedSpeed != 1)
        ApplySpeed(1.0f);

    if (f[LVMENG_FEAT_HP] && v[LVMENG_FEAT_HP] > 0 && ability)
        ApplyHP(ability, v[LVMENG_FEAT_HP]);

    if (f[LVMENG_FEAT_SKILL] && (ability || motion))
        ApplySkills(ability, motion);

    if (f[LVMENG_FEAT_JUMP] && motion)
        ApplyJump(motion);

    if (ability && (f[LVMENG_FEAT_DMG] || g_damageApplied > 1))
        ApplyDamage(ability, f[LVMENG_FEAT_DMG] ? v[LVMENG_FEAT_DMG] : 1);

    static long long lastSummary = 0;
    long long now = NowMs();
    if (now - lastSummary >= 5000) {
        lastSummary = now;
        int32_t hp = 0, jump = 0;
        float spd = 0.0f, cam = 0.0f, fixed = 0.0f, dmg44 = 0.0f;
        float ult = 0.0f, en = 0.0f, sen = 0.0f;
        if (ability && S.mGetHP) InvokeI32(S.mGetHP, ability, nullptr, hp, "summary.hp");
        if (motion && S.mGetJump) InvokeI32(S.mGetJump, motion, nullptr, jump, "summary.jump");
        if (IsObj(g_time) && S.mGetDebugSpeed)
            InvokeF32(S.mGetDebugSpeed, g_time, nullptr, spd, "summary.speed");
        if (ability && S.mGetUlt) InvokeF32(S.mGetUlt, ability, nullptr, ult, "summary.ult");
        if (ability && S.mGetEnergy) InvokeF32(S.mGetEnergy, ability, nullptr, en, "summary.energy");
        if (ability && S.mGetSpecialEnergy)
            InvokeF32(S.mGetSpecialEnergy, ability, nullptr, sen, "summary.specialEnergy");
        /* 变速真实生效点：CompTime.cameraScale / fixedSpeed（静态依据：
         * SystemTime.ApplyGlobalSpeed 写 cameraScale，CompTime.CalculateSpeed
         * 用 cameraScale 算 fixedSpeed）。 */
        if (mono && S.mMainEntity && S.mGetCompTime) {
            void* ent = Invoke(S.mMainEntity, mono, nullptr, "summary.mainEntity");
            void* ed = UnboxRaw(ent);
            if (ed) {
                void* ea[1] = { ed };
                void* ct = Invoke(S.mGetCompTime, nullptr, ea, "summary.GetCompTime");
                if (IsObj(ct)) {
                    if (S.mGetCamScale)
                        InvokeF32(S.mGetCamScale, ct, nullptr, cam, "summary.cameraScale");
                    if (S.offFixedSpeed > 0 && S.offFixedSpeed < 0x10000 &&
                        Il2Cpp::IsReadableRange((uintptr_t)ct + S.offFixedSpeed, sizeof(float)))
                        memcpy(&fixed, (char*)ct + S.offFixedSpeed, sizeof(float));
                }
            }
        }
        if (ability && S.mGetProperty && S.mGetPropValue) {
            uint32_t pid = 44;
            void* pa[1] = { &pid };
            void* pp = Invoke(S.mGetProperty, ability, pa, "summary.GetProperty44");
            if (IsObj(pp)) InvokeF32(S.mGetPropValue, pp, nullptr, dmg44, "summary.prop44");
        }
        LB_LOGI("tick hp=%d spd=%.2f cam=%.2f fixed=%.2f dmg44=%.2f ult=%.1f en=%.1f sen=%.1f jump=%d "
                "enable[hp=%d spd=%d dmg=%d sk=%d jp=%d] ui[hp=%d spd=%d dmg=%d]",
                hp, spd, cam, fixed, dmg44, ult, en, sen, jump,
                (int)f[LVMENG_FEAT_HP], (int)f[LVMENG_FEAT_SPD], (int)f[LVMENG_FEAT_DMG],
                (int)f[LVMENG_FEAT_SKILL], (int)f[LVMENG_FEAT_JUMP],
                v[LVMENG_FEAT_HP], v[LVMENG_FEAT_SPD], v[LVMENG_FEAT_DMG]);
    }
}

/* ---------------- AOT 锚点：跨场景每帧入口 ----------------
 * 主界面会销毁 LocalLoader 的 GameStart/MonoHotUpdate，CameraAspect 也可能不在；
 * 因此额外挂 Unity.InputSystem.InputSystem.Update（静态，每帧）与
 * CinemachineBrain.LateUpdate/FixedUpdate（有相机就在跑）。
 * 这些程序集都不在 assets/dhe/*.mv.bytes 的 DHE 名单内，是 AOT。 */
typedef void (*VoidThisFn)(void*);

struct Anchor {
    const char* asmName;
    const char* ns;
    const char* cls;
    const char* method;
    const char* tag;
    bool isStatic;
    void* fn;
    void* orig;
};

static Anchor g_anchors[6] = {
    {"Assembly-LocalLoader", "ACT.LocalLoader", "CameraAspectRatioLimiter", "Update", "CameraAspectRatioLimiter.Update", false, nullptr, nullptr},
    {"Assembly-LocalLoader", "ACT.LocalLoader", "GameStart", "Update", "GameStart.Update", false, nullptr, nullptr},
    {"Assembly-LocalLoader", "ACT.LocalLoader", "StratificationComponent", "Update", "StratificationComponent.Update", false, nullptr, nullptr},
    {"Assembly-LocalLoader", "ACT.LocalLoader", "MonoHotUpdate", "Update", "MonoHotUpdate.Update", false, nullptr, nullptr},
    {"Unity.InputSystem", "UnityEngine.InputSystem", "InputSystem", "Update", "InputSystem.Update", true, nullptr, nullptr},
    {"Cinemachine", "Cinemachine", "CinemachineBrain", "LateUpdate", "CinemachineBrain.LateUpdate", false, nullptr, nullptr},
};

static void TickOnMain(const char* tag) {
    uint32_t n = g_hookHits.fetch_add(1, std::memory_order_relaxed);
    if (n < 8) {
        char tn[32];
        ReadThreadName(tn, sizeof(tn));
        LB_LOGI("AOT anchor %s hit #%u thread=%s", tag, (unsigned)(n + 1), tn);
    }

    long long now = NowMs();
    long long last = g_lastTickMs.load(std::memory_order_relaxed);
    if (now - last < 100) return;
    g_lastTickMs.store(now, std::memory_order_relaxed);

    static thread_local bool in = false;
    if (in) return;
    in = true;
    try { TickNow(); } catch (...) { LB_LOGW("TickNow C++ exception (%s)", tag); }
    in = false;
}

static void Anchor0(void* s) {
    TickOnMain(g_anchors[0].tag);
    if (g_anchors[0].orig) ((VoidThisFn)g_anchors[0].orig)(s);
}
static void Anchor1(void* s) {
    TickOnMain(g_anchors[1].tag);
    if (g_anchors[1].orig) ((VoidThisFn)g_anchors[1].orig)(s);
}
static void Anchor2(void* s) {
    TickOnMain(g_anchors[2].tag);
    if (g_anchors[2].orig) ((VoidThisFn)g_anchors[2].orig)(s);
}
static void Anchor3(void* s) {
    TickOnMain(g_anchors[3].tag);
    if (g_anchors[3].orig) ((VoidThisFn)g_anchors[3].orig)(s);
}
static void Anchor4Static() {
    TickOnMain(g_anchors[4].tag);
    if (g_anchors[4].orig) ((void (*)())g_anchors[4].orig)();
}
static void Anchor5(void* s) {
    TickOnMain(g_anchors[5].tag);
    if (g_anchors[5].orig) ((VoidThisFn)g_anchors[5].orig)(s);
}

static void* g_thunks[6] = {
    (void*)Anchor0, (void*)Anchor1, (void*)Anchor2,
    (void*)Anchor3, (void*)Anchor4Static, (void*)Anchor5,
};

static void* MethodPointer(void* mi) { return mi ? *(void**)mi : nullptr; }

static bool InstallAnchor(int i) {
    Anchor& h = g_anchors[i];
    if (h.fn) return true;
    if (!A().ready) return false;

    void* img = nullptr;
    void* d = A().domain_get ? A().domain_get() : nullptr;
    if (d && A().domain_assembly_open) {
        void* asmObj = A().domain_assembly_open(d, h.asmName);
        if (asmObj) img = A().ImageOf(asmObj);
    }
    if (!img) img = FindImageByName(h.asmName);
    if (!img) return false;
    void* cls = A().ClassFromName(img, h.ns, h.cls);
    if (!cls) return false;
    void* mi = GetMethodStrict(cls, h.method, 0);
    if (!mi) return false;

    void* fn = MethodPointer(mi);
    /* 1.1.4 的 libil2cpp 代码页在 maps 里是 rw-p（FairGuard 解密后再执行），
     * IsExecutableRange 会误判；r24 实测 DobbyHook 对这类 AOT 方法可装。 */
    if (!fn || !Il2Cpp::IsReadableRange((uintptr_t)fn, 16)) {
        LB_LOGW("%s methodPointer=%p not readable -> skip", h.tag, fn);
        return false;
    }

    void* orig = nullptr;
    int rc = DobbyHook(fn, g_thunks[i], (void**)&orig);
    if (rc != 0 || !orig) {
        LB_LOGW("%s hook failed @ %p rc=%d orig=%p", h.tag, fn, rc, orig);
        return false;
    }
    h.fn = fn;
    h.orig = orig;
    LB_LOGI("%s hook ok @ %p orig=%p (AOT)", h.tag, fn, orig);
    return true;
}

static void* BackgroundLoop(void*) {
    for (int i = 0; i < 600; i++) {
        if (A().ready) break;
        if ((i % 10) == 0 && A().Load()) break;
        usleep(100 * 1000);
    }
    InitExports();

    /* il2cpp 初始化完成前 class_from_name 会让进程 SIGSEGV（2026-12-11 实测 5s）。
     * 固定等 20s 再首次触碰 LocalLoader 的 AOT 类；Load 本身只解析符号。 */
    LB_LOGI("battle api ready=%d; wait 20s before LocalLoader AOT touch", (int)A().ready);
    for (int i = 0; i < 40; i++) {
        SleepMs(500);
        if ((i % 10) == 9) LB_LOGI("battle wait %d/20s", (i + 1) / 2);
    }

    /* 后台线程必须先 attach；未 attach 直接 class_from_name 会在 libil2cpp 内
     * SIGSEGV（r27 实测 fault addr 0x0，tid 非 UnityMain）。 */
    bool attached = Attach();
    LB_LOGI("background il2cpp attach=%d", (int)attached);
    if (!attached) {
        LB_LOGW("anchor install skipped: background thread not attached");
    }

    int ok = 0;
    if (attached) {
    for (int i = 0; i < 6; i++) if (InstallAnchor(i)) ok++;
    }
    LB_LOGI("AOT anchors installed=%d/6 (LocalLoader/InputSystem/Cinemachine are AOT)", ok);

    /* 维护循环：只补装锚点/打统计，不调用任何游戏对象。 */
    for (;;) {
        SleepMs(5000);
        if (attached) {
            for (int i = 0; i < 6; i++) {
                if (!g_anchors[i].fn) InstallAnchor(i);
            }
        }
        uint32_t hits = g_hookHits.load(std::memory_order_relaxed);
        long long age = NowMs() - g_lastTickMs.load(std::memory_order_relaxed);
        LB_LOGI("anchor stats hits=%u tickAge=%lldms fn[%p/%p/%p/%p/%p/%p]",
                hits, age,
                g_anchors[0].fn, g_anchors[1].fn, g_anchors[2].fn,
                g_anchors[3].fn, g_anchors[4].fn, g_anchors[5].fn);
        if (hits == 0) LB_LOGW("no AOT anchor hit yet; features cannot run");
    }
    return nullptr;
}

static void StartBackground() {
    pthread_t th;
    if (pthread_create(&th, nullptr, BackgroundLoop, nullptr) == 0) pthread_detach(th);
    else LB_LOGE("background thread create failed");
}

}  // namespace

extern "C" void LvmengBattle_Start(void) { StartBackground(); }

__attribute__((constructor)) static void Lvmeng_BattleCtor() {
    static int once = 0;
    if (once) return;
    once = 1;
    StartBackground();
}
