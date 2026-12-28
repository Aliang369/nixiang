/* ================================================================
 *  星光菜单游戏模块 — 元气骑士 (com.ChillyRoom.DungeonShooter) 8.9.0 / vc80900
 *
 *  game_id = yqqs
 *  引擎：Unity IL2CPP + HybridCLR（RGScript.dll 热更程序集，纯解释执行）
 *  路线：新 mod-menu 私有 hook（XGYX 载荷 + Guard v2）+ 数据层直改（无 inline hook、不扫堆）
 *
 *  活实例路径（运行时按名解析，不写死偏移）：
 *    RGGameSceneManager.instance -> baseController（本地玩家控制器）
 *    -> _attributeProxy / hand / _skills / _skillIndex
 *
 *  六功能：
 *    1 无限资源：UiBridge 写 SharedPreferences（gems/last_gems=9999999、var_gems=0、
 *      furniture_fish_chips/ad_coin_count/reborn_card=9999）；ItemData.data 的
 *      materials/seeds/tokenTickets/specialTickets 全写 9999（material_gem=9999999），
 *      并补齐缺失的 33 个货币/材料键；每 5 tick 回填。
 *    2 伤害倍率：RGWeapon.bulletsInfo[i].damage = 原值 * 倍率
 *    3 无敌：RoleAttributeProxy._hitProtected = 1（每 tick 重写）
 *    4 无限技能：SkillInfo.count = maxCount / time = 0；RoleAttributePlayer.this_skill_time 抬高
 *    5 移速倍率：RoleAttributeProxy._speedValue._baseValue = 原值 * 倍率 + _dirty
 *    6 射速倍率：RGWeapon.weapon_speed = 原值 * 倍率；AOT Animator.get_speed/set_speed
 *      同步 anim.speed = 原动画速度 * 倍率
 *
 *  热更类名在 klass+0x10、方法名在 MethodInfo+0x18；不要对热更方法调 il2cpp_runtime_invoke。
 * ================================================================ */

#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"
#include "Dobby/dobby.h"

#define YLOG_TAG "Yqqs"
#define YLOGI(...) __android_log_print(ANDROID_LOG_INFO, YLOG_TAG, __VA_ARGS__)
#define YLOGW(...) __android_log_print(ANDROID_LOG_WARN, YLOG_TAG, __VA_ARGS__)
#define YLOGE(...) __android_log_print(ANDROID_LOG_ERROR, YLOG_TAG, __VA_ARGS__)
#define YTAG "[Yqqs] "
static const char* kLib = "libil2cpp.so";
static const int kGemsValue = 9999999;
static const int kResValue = 9999;

enum YqqsFeatBit {
    FB_RES = 0, FB_DMG = 1, FB_INV = 2, FB_SKILL = 3, FB_MSPEED = 4, FB_FSPEED = 5
};
static std::atomic<uint32_t> g_unavailMask{0};
static inline bool IsUnavailable(int bit) { return (g_unavailMask.load() & (1u << bit)) != 0; }
static void MarkUnavailable(int bit, const char* why) {
    uint32_t m = 1u << bit;
    if (!(g_unavailMask.fetch_or(m) & m)) YLOGW(YTAG "unavailable[%d]: %s", bit, why);
}

using Il2Cpp::GetApi;
using Il2Cpp::ReadI32;
using Il2Cpp::ReadF32;
using Il2Cpp::ReadU8;
using Il2Cpp::WriteI32;
using Il2Cpp::WriteF32;
using Il2Cpp::WriteU8;

namespace {

std::atomic<bool> g_libReady{false};
std::atomic<bool> g_res{false};
std::atomic<bool> g_inv{false};
std::atomic<bool> g_skill{false};
std::atomic<int>  g_dmg{1};
std::atomic<int>  g_mspeed{1};
std::atomic<int>  g_fspeed{1};

JavaVM* g_vm = nullptr;
jclass g_uiClass = nullptr;
jmethodID g_uiApply = nullptr;
jmethodID g_uiRestore = nullptr;
bool g_managedCtxOk = false;
bool g_classesReady = false;
int  g_resolveTries = 0;
uint32_t g_tick = 0;

inline void* UnTag(void* p) {
    return (void*)((uintptr_t)p & 0x00FFFFFFFFFFFFFFULL);
}
inline bool OkPtr(void* p) {
    return p && Il2Cpp::IsValidHeapPtr(p);
}
inline void* PtrAt(void* obj, size_t off) {
    return UnTag(*(void**)((uintptr_t)obj + off));
}

/* ---- 字段/方法按名解析（热更 klass 布局：名字在 +0x10 / MethodInfo+0x18） ---- */
void* FindFieldDeep(void* klass, const char* name, size_t* outOff) {
    if (outOff) *outOff = 0;
    auto& api = GetApi();
    if (!klass || !name || !api.class_fields || !api.field_name) return nullptr;
    void* k = klass;
    for (int d = 0; d < 16 && k; d++) {
        void* it = nullptr;
        int guard = 0;
        while (void* f = api.class_fields(k, &it)) {
            if (++guard > 4096) break;
            const char* fn = api.field_name(f);
            if (fn && strcmp(fn, name) == 0) {
                if (outOff && api.field_offset) *outOff = api.field_offset(f);
                return f;
            }
        }
        if (!api.class_parent) break;
        k = UnTag(api.class_parent(k));
    }
    return nullptr;
}

size_t FieldOffDeep(void* klass, const char* name) {
    size_t off = 0;
    FindFieldDeep(klass, name, &off);
    return off;
}

void* FindMethodDeep(void* klass, const char* name, int argc) {
    auto& api = GetApi();
    if (!klass || !name || !api.class_methods) return nullptr;
    void* k = klass;
    for (int d = 0; d < 16 && k; d++) {
        void* it = nullptr;
        int guard = 0;
        while (void* mi = api.class_methods(k, &it)) {
            if (++guard > 8192) break;
            const char* mn = *(const char**)((uintptr_t)mi + 0x18);
            if (!mn) continue;
            if (strcmp(mn, name) != 0) continue;
            if (argc < 0 || !api.method_param_count ||
                (int)api.method_param_count(mi) == argc) return mi;
        }
        if (!api.class_parent) break;
        k = UnTag(api.class_parent(k));
    }
    return nullptr;
}

void* FindImageByName(const char* name) {
    auto& api = GetApi();
    void* dom = api.Domain();
    if (!dom) return nullptr;
    if (api.domain_assembly_open) {
        void* a = nullptr;
        Il2Cpp::SafeProbe([&]() -> bool {
            a = api.domain_assembly_open(dom, name);
            return a != nullptr;
        });
        if (a && api.assembly_image) {
            void* img = (void*)api.assembly_image(a);
            if (img) return img;
        }
    }
    typedef const char* (*img_name_t)(void*);
    void* fn = Il2Cpp::ResolveExport("il2cpp_image_get_name");
    if (!fn) return nullptr;
    img_name_t imgName = (img_name_t)fn;
    size_t n = 0;
    void** asms = api.Assemblies(&n);
    if (!asms) return nullptr;
    for (size_t i = 0; i < n; i++) {
        void* a = asms[i];
        if (!a) continue;
        void* img = api.assembly_image ? (void*)api.assembly_image(a) : nullptr;
        if (!img) continue;
        const char* nm = imgName(img);
        if (nm && strcmp(nm, name) == 0) return img;
    }
    return nullptr;
}

void* FindClassInHotfixImage(void* img, const char* name) {
    auto& api = GetApi();
    if (!img || !api.image_class_count || !api.image_class) return nullptr;
    uint32_t n = api.image_class_count(img);
    if (n == 0 || n > 60000) return nullptr;
    for (uint32_t i = 0; i < n; i++) {
        void* k = api.image_class(img, i);
        if (!k) continue;
        const char* cn = *(const char**)((uintptr_t)k + 0x10);
        if (cn && strcmp(cn, name) == 0) return k;
    }
    return nullptr;
}

/* ---- 初始化/类缓存 ---- */
void* g_clsGsm = nullptr;
void* g_fieldGsmInstance = nullptr;
size_t g_offGsmBase = 0;
void* g_clsItemData = nullptr;
void* g_fieldItemData = nullptr;

struct PlayerOff { void* cls = nullptr; size_t proxy = 0, hand = 0, skills = 0, skillIndex = 0; bool ok = false; };
PlayerOff g_po;
struct ProxyOff { void* cls = nullptr; size_t hitProtected = 0, speedValue = 0, client = 0; bool ok = false; };
ProxyOff g_xo;
struct RpOff { void* cls = nullptr; size_t thisSkillTime = 0, reloading = 0; bool ok = false; };
RpOff g_ro;
struct SkillOff { void* cls = nullptr; size_t maxTime = 0, time = 0, maxCount = 0, count = 0, baseCooldown = 0, skillHaste = 0, skillRealHaste = 0; bool ok = false; };
SkillOff g_so;
struct ListOff { void* cls = nullptr; size_t items = 0, size = 0; bool ok = false; };
ListOff g_lists[8]; int g_listN = 0;
struct HandOff { void* cls = nullptr; size_t frontWeapon = 0; bool ok = false; };
HandOff g_ho;
struct WeaponOff { void* cls = nullptr; size_t bullets = 0, speed = 0, anim = 0; bool ok = false; };
WeaponOff g_wo;
struct AnimApi { bool tried = false; void* getSpeed = nullptr; void* setSpeed = nullptr; };
AnimApi g_animApi;
struct BulletOff { void* cls = nullptr; size_t damage = 0; bool ok = false; };
BulletOff g_bo;
struct SpeedOff { void* cls = nullptr; size_t base = 0, dirty = 0; bool ok = false; };
SpeedOff g_vo;

bool ResolveAllUnsafe() {
    auto& api = GetApi();
    void* img = FindImageByName("RGScript.dll");
    if (!img) return false;
    g_clsGsm = FindClassInHotfixImage(img, "RGGameSceneManager");
    g_clsItemData = FindClassInHotfixImage(img, "ItemData");
    if (g_clsItemData) g_fieldItemData = FindFieldDeep(g_clsItemData, "_data", nullptr);
    if (!g_clsItemData) YLOGW(YTAG "ItemData class missing (resource materials unavailable)");
    else if (!g_fieldItemData) YLOGW(YTAG "ItemData._data missing (resource materials unavailable)");
    if (!g_clsGsm) return false;
    g_fieldGsmInstance = FindFieldDeep(g_clsGsm, "instance", nullptr);
    g_offGsmBase = FieldOffDeep(g_clsGsm, "baseController");
    if (!g_fieldGsmInstance || !g_offGsmBase) {
        YLOGW(YTAG "resolve fail gsm=%p instField=%p baseOff=%zu",
             g_clsGsm, g_fieldGsmInstance, g_offGsmBase);
        MarkUnavailable(FB_DMG, "RGGameSceneManager fields missing");
        MarkUnavailable(FB_INV, "RGGameSceneManager fields missing");
        MarkUnavailable(FB_SKILL, "RGGameSceneManager fields missing");
        MarkUnavailable(FB_MSPEED, "RGGameSceneManager fields missing");
        MarkUnavailable(FB_FSPEED, "RGGameSceneManager fields missing");
        return false;
    }
    YLOGI(YTAG "classes ok gsm=%p baseOff=%zu itemData=%p itemDataField=%p",
         g_clsGsm, g_offGsmBase, g_clsItemData, g_fieldItemData);
    return true;
}

bool EnsureClasses() {
    if (g_classesReady) return true;
    if (!g_libReady.load()) return false;
    bool ok = Il2Cpp::SafeProbe([&]() -> bool { return ResolveAllUnsafe(); });
    if (ok) { g_classesReady = true; return true; }
    if ((++g_resolveTries % 10) == 1) YLOGW(YTAG "classes not ready yet (try %d)", g_resolveTries);
    return false;
}

void* GetPlayer() {
    auto& api = GetApi();
    if (!g_classesReady || !g_fieldGsmInstance || !api.field_static_get) return nullptr;
    void* gsm = nullptr;
    api.field_static_get(g_fieldGsmInstance, &gsm);
    gsm = UnTag(gsm);
    if (!OkPtr(gsm)) return nullptr;
    void* p = PtrAt(gsm, g_offGsmBase);
    if (!OkPtr(p)) return nullptr;
    void* pc = UnTag(api.object_class(p));
    if (!g_po.ok || g_po.cls != pc) {
        g_po.cls = pc;
        g_po.proxy = FieldOffDeep(pc, "_attributeProxy");
        g_po.hand = FieldOffDeep(pc, "hand");
        g_po.skills = FieldOffDeep(pc, "_skills");
        g_po.skillIndex = FieldOffDeep(pc, "_skillIndex");
        if (!g_po.proxy) {
            MarkUnavailable(FB_INV, "RGController._attributeProxy missing");
            MarkUnavailable(FB_MSPEED, "RGController._attributeProxy missing");
            MarkUnavailable(FB_SKILL, "RGController._attributeProxy missing");
        }
        if (!g_po.hand) {
            MarkUnavailable(FB_DMG, "RGController.hand missing");
            MarkUnavailable(FB_FSPEED, "RGController.hand missing");
        }
        if (!g_po.skills) MarkUnavailable(FB_SKILL, "RGController._skills missing");
        g_po.ok = (g_po.proxy != 0) || (g_po.hand != 0) || (g_po.skills != 0);
        if (!g_po.ok) YLOGW(YTAG "player fields missing proxy=%zu hand=%zu skills=%zu idx=%zu",
                           g_po.proxy, g_po.hand, g_po.skills, g_po.skillIndex);
    }
    return g_po.ok ? p : nullptr;
}

void ResolveProxyOff(void* cls) {
    g_xo.cls = cls;
    g_xo.hitProtected = FieldOffDeep(cls, "_hitProtected");
    g_xo.speedValue = FieldOffDeep(cls, "_speedValue");
    g_xo.client = FieldOffDeep(cls, "<Client>k__BackingField");
    g_xo.ok = (g_xo.hitProtected != 0) || (g_xo.speedValue != 0) || (g_xo.client != 0);
    if (!g_xo.hitProtected) MarkUnavailable(FB_INV, "RoleAttributeProxy._hitProtected missing");
    if (!g_xo.speedValue) MarkUnavailable(FB_MSPEED, "RoleAttributeProxy._speedValue missing");
    if (!g_xo.client) MarkUnavailable(FB_SKILL, "RoleAttributeProxy.<Client> missing");
    if (!g_xo.ok) YLOGW(YTAG "proxy fields missing hit=%zu speed=%zu client=%zu",
                       g_xo.hitProtected, g_xo.speedValue, g_xo.client);
}
void ResolveRpOff(void* cls) {
    g_ro.cls = cls;
    g_ro.thisSkillTime = FieldOffDeep(cls, "this_skill_time");
    g_ro.reloading = FieldOffDeep(cls, "reloading");
    g_ro.ok = g_ro.thisSkillTime != 0;
    if (!g_ro.ok) MarkUnavailable(FB_SKILL, "RoleAttributePlayer.this_skill_time missing");
}
void ResolveSkillOff(void* cls) {
    g_so.cls = cls;
    g_so.maxTime = FieldOffDeep(cls, "maxTime");
    g_so.time = FieldOffDeep(cls, "time");
    g_so.maxCount = FieldOffDeep(cls, "maxCount");
    g_so.count = FieldOffDeep(cls, "count");
    g_so.baseCooldown = FieldOffDeep(cls, "baseCooldown");
    g_so.skillHaste = FieldOffDeep(cls, "skillHaste");
    g_so.skillRealHaste = FieldOffDeep(cls, "skillRealHaste");
    g_so.ok = g_so.maxCount && g_so.count && g_so.baseCooldown;
    if (!g_so.ok) MarkUnavailable(FB_SKILL, "SkillInfo fields missing");
    if (!g_so.ok) YLOGW(YTAG "skill fields missing maxCount=%zu count=%zu cd=%zu",
                       g_so.maxCount, g_so.count, g_so.baseCooldown);
}
void ResolveHandOff(void* cls) {
    g_ho.cls = cls;
    g_ho.frontWeapon = FieldOffDeep(cls, "front_weapon");
    g_ho.ok = g_ho.frontWeapon != 0;
    if (!g_ho.ok) { MarkUnavailable(FB_DMG, "RGBaseHand.front_weapon missing"); MarkUnavailable(FB_FSPEED, "RGBaseHand.front_weapon missing"); }
}
void ResolveWeaponOff(void* cls) {
    g_wo.cls = cls;
    g_wo.bullets = FieldOffDeep(cls, "bulletsInfo");
    g_wo.speed = FieldOffDeep(cls, "weapon_speed");
    g_wo.anim = FieldOffDeep(cls, "anim");
    g_wo.ok = (g_wo.bullets != 0) || (g_wo.speed != 0);
    if (!g_wo.bullets) MarkUnavailable(FB_DMG, "RGWeapon.bulletsInfo missing");
    if (!g_wo.speed) MarkUnavailable(FB_FSPEED, "RGWeapon.weapon_speed missing");
    if (!g_wo.ok) YLOGW(YTAG "weapon fields missing bullets=%zu speed=%zu anim=%zu", g_wo.bullets, g_wo.speed, g_wo.anim);
}
void EnsureAnimApi() {
    if (g_animApi.tried) return;
    g_animApi.tried = true;
    auto& api = GetApi();
    const char* imgs[] = {"UnityEngine.AnimationModule.dll", "UnityEngine.CoreModule.dll", "UnityEngine.dll"};
    void* img = nullptr; void* cls = nullptr;
    for (int i = 0; i < 3 && !cls; i++) {
        img = FindImageByName(imgs[i]);
        if (img && api.class_from_name) cls = api.class_from_name(img, "UnityEngine", "Animator");
    }
    if (cls) {
        if (api.class_method) {
            g_animApi.getSpeed = api.class_method(cls, "get_speed", 0);
            g_animApi.setSpeed = api.class_method(cls, "set_speed", 1);
        }
        if (!g_animApi.getSpeed) g_animApi.getSpeed = FindMethodDeep(cls, "get_speed", 0);
        if (!g_animApi.setSpeed) g_animApi.setSpeed = FindMethodDeep(cls, "set_speed", 1);
    }
    YLOGI(YTAG "Animator api img=%p cls=%p get=%p set=%p", img, cls, g_animApi.getSpeed, g_animApi.setSpeed);
}
bool AnimGetSpeed(void* anim, float* out) {
    EnsureAnimApi();
    auto& api = GetApi();
    if (!anim || !out || !g_animApi.getSpeed || !api.runtime_invoke) return false;
    void* exc = nullptr;
    void* r = api.runtime_invoke(g_animApi.getSpeed, anim, nullptr, &exc);
    if (exc || !OkPtr(r)) return false;
    *out = ReadF32(r, 16);
    return true;
}
void AnimSetSpeed(void* anim, float v) {
    EnsureAnimApi();
    auto& api = GetApi();
    if (!anim || !g_animApi.setSpeed || !api.runtime_invoke) return;
    float f = v;
    void* args[1] = { &f };
    void* exc = nullptr;
    api.runtime_invoke(g_animApi.setSpeed, anim, args, &exc);
    static bool once = false;
    if (exc && !once) { once = true; YLOGW(YTAG "Animator.set_speed threw exc=%p anim=%p v=%.3f", exc, anim, v); }
}
void ResolveBulletOff(void* cls) {
    g_bo.cls = cls;
    g_bo.damage = FieldOffDeep(cls, "damage");
    g_bo.ok = g_bo.damage != 0;
    if (!g_bo.ok) MarkUnavailable(FB_DMG, "bullet damage field missing");
}
void ResolveSpeedOff(void* cls) {
    g_vo.cls = cls;
    g_vo.base = FieldOffDeep(cls, "_baseValue");
    g_vo.dirty = FieldOffDeep(cls, "_dirty");
    g_vo.ok = g_vo.base && g_vo.dirty;
    if (!g_vo.ok) MarkUnavailable(FB_MSPEED, "RoleAttributeValue._baseValue/_dirty missing");
    if (!g_vo.ok) YLOGW(YTAG "speed value fields missing base=%zu dirty=%zu", g_vo.base, g_vo.dirty);
}
bool GetListOff(void* cls, size_t* items, size_t* size) {
    for (int i = 0; i < g_listN; i++) {
        if (g_lists[i].cls == cls && g_lists[i].ok) {
            *items = g_lists[i].items; *size = g_lists[i].size; return true;
        }
    }
    ListOff lo; lo.cls = cls;
    lo.items = FieldOffDeep(cls, "_items");
    lo.size = FieldOffDeep(cls, "_size");
    lo.ok = lo.items && lo.size;
    if (!lo.ok) return false;
    if (g_listN < 8) g_lists[g_listN++] = lo;
    *items = lo.items; *size = lo.size; return true;
}

void* ListItemOf(void* list, int idx) {
    auto& api = GetApi();
    void* lc = UnTag(api.object_class(list));
    size_t io = 0, so = 0;
    if (!GetListOff(lc, &io, &so)) return nullptr;
    int sz = ReadI32(list, so);
    if (idx < 0 || idx >= sz) return nullptr;
    void* arr = PtrAt(list, io);
    if (!OkPtr(arr)) return nullptr;
    int maxLen = ReadI32(arr, 0x18);
    if (idx >= maxLen) return nullptr;
    void* it = UnTag(*(void**)((uintptr_t)arr + 0x20 + (size_t)idx * 8));
    return OkPtr(it) ? it : nullptr;
}

/* ---- ① 无限资源（直接改 Android SharedPreferences，不走 IL2CPP runtime_invoke） ---- */
std::atomic<bool> g_gemsPostedOn{false};
void CallUiGems(jmethodID mid, bool restore) {
    if (!g_vm || !g_uiClass || !mid) return;
    JNIEnv* env = nullptr;
    bool detach = false;
    if (g_vm->GetEnv((void**)&env, JNI_VERSION_1_6) != JNI_OK) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
        detach = true;
    }
    jstring res = nullptr;
    if (!restore) res = (jstring)env->CallStaticObjectMethod(g_uiClass, mid, (jint)kGemsValue);
    else res = (jstring)env->CallStaticObjectMethod(g_uiClass, mid);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        YLOGW(YTAG "UiBridge gems java exception");
    } else if (res) {
        const char* cs = env->GetStringUTFChars(res, nullptr);
        if (!cs || strcmp(cs, "same") != 0) YLOGI(YTAG "UiBridge gems: %s", cs ? cs : "(null)");
        if (cs) env->ReleaseStringUTFChars(res, cs);
        env->DeleteLocalRef(res);
    }
    if (detach) g_vm->DetachCurrentThread();
}
uint32_t g_gemsLastTick = 0;
void ApplyGems(bool on) {
    if (on) {
        g_gemsPostedOn.store(true);
        if (g_gemsLastTick == 0 || (g_tick - g_gemsLastTick) >= 5) {
            g_gemsLastTick = g_tick ? g_tick : 1;
            CallUiGems(g_uiApply, false);
        }
    } else {
        if (g_gemsPostedOn.exchange(false)) {
            g_gemsLastTick = 0;
            CallUiGems(g_uiRestore, true);
        }
    }
}
extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_yqqs_UiBridge_register(JNIEnv* env, jclass) {
    jclass cls = env->FindClass("com/starry/magic/yqqs/UiBridge");
    if (!cls) { env->ExceptionClear(); YLOGW(YTAG "UiBridge FindClass failed"); return; }
    jmethodID ap = env->GetStaticMethodID(cls, "applyGems", "(I)Ljava/lang/String;");
    jmethodID rs = env->GetStaticMethodID(cls, "restoreGems", "()Ljava/lang/String;");
    if (!ap || !rs) { env->ExceptionClear(); env->DeleteLocalRef(cls); YLOGW(YTAG "UiBridge gems methods missing"); return; }
    if (g_uiClass) env->DeleteGlobalRef(g_uiClass);
    g_uiClass = (jclass)env->NewGlobalRef(cls);
    g_uiApply = ap; g_uiRestore = rs;
    env->DeleteLocalRef(cls);
    YLOGI(YTAG "UiBridge registered (SharedPreferences) apply=%p restore=%p", ap, rs);
}

/* ---- ①b ItemData 材料/货币/种子/票券直接写 9999 ---- */
struct ItemOff { void* cls = nullptr; size_t materials = 0, seeds = 0, token = 0, special = 0; bool tried = false; };
ItemOff g_io;
struct DictOff { void* cls = nullptr; size_t entries = 0, count = 0; bool tried = false, ok = false; };
DictOff g_dict;
bool DictResolve(void* d) {
    auto& api = GetApi();
    void* cls = UnTag(api.object_class(d));
    if (g_dict.tried && g_dict.cls == cls) return g_dict.ok;
    g_dict.cls = cls; g_dict.tried = true;
    g_dict.entries = FieldOffDeep(cls, "entries");
    if (!g_dict.entries) g_dict.entries = FieldOffDeep(cls, "_entries");
    g_dict.count = FieldOffDeep(cls, "count");
    if (!g_dict.count) g_dict.count = FieldOffDeep(cls, "_count");
    g_dict.ok = g_dict.entries && g_dict.count;
    YLOGI(YTAG "Dictionary fields cls=%p entries=%zu count=%zu ok=%d", cls, g_dict.entries, g_dict.count, g_dict.ok);
    return g_dict.ok;
}
int StrLenSafe(void* s) {
    if (!OkPtr(s)) return -1;
    int len = ReadI32(s, 0x10);
    return (len >= 0 && len < 256) ? len : -1;
}
void StrToAscii(void* s, char* out, size_t cap) {
    if (!out || cap < 2) return;
    out[0] = 0;
    int len = StrLenSafe(s);
    if (len < 0) return;
    size_t n = 0;
    for (int i = 0; i < len && n + 1 < cap; i++) {
        unsigned short c = *(unsigned short*)((uintptr_t)s + 0x14 + 2 * i);
        out[n++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    out[n] = 0;
}
int SetDictIntValues(void* d, const char* label, bool logSample, bool gemSpecial) {
    if (!OkPtr(d) || !DictResolve(d)) return 0;
    void* arr = PtrAt(d, g_dict.entries);
    int cnt = ReadI32(d, g_dict.count);
    if (!OkPtr(arr)) { if (logSample) YLOGI(YTAG "dict %s empty cnt=%d", label, cnt); return 0; }
    int maxLen = ReadI32(arr, 0x18);
    if (cnt > maxLen) cnt = maxLen;
    if (cnt < 0) cnt = 0;
    int valid = 0, changed = 0;
    char samples[6][40]; int sn = 0;
    for (int i = 0; i < cnt; i++) {
        uintptr_t e = (uintptr_t)arr + 0x20 + (size_t)i * 0x18;
        void* key = UnTag(*(void**)(e + 8));
        if (!OkPtr(key)) continue;
        int len = StrLenSafe(key);
        if (len < 0) continue;
        valid++;
        char kb2[40]; kb2[0] = 0;
        if (gemSpecial || (logSample && sn < 6)) StrToAscii(key, kb2, sizeof(kb2));
        int target = (gemSpecial && strcmp(kb2, "material_gem") == 0) ? kGemsValue : kResValue;
        int cur = ReadI32((void*)e, 16);
        if (cur != target) { WriteI32((void*)e, 16, target); changed++; }
        if (logSample && sn < 6 && kb2[0]) { strncpy(samples[sn], kb2, 39); samples[sn][39] = 0; sn++; }
    }
    if (logSample) {
        char kb[300]; kb[0] = 0;
        for (int i = 0; i < sn; i++) {
            if (i) strncat(kb, ",", sizeof(kb) - strlen(kb) - 1);
            strncat(kb, samples[i], sizeof(kb) - strlen(kb) - 1);
        }
        YLOGI(YTAG "dict %s cnt=%d valid=%d changed=%d sample=%s", label, cnt, valid, changed, kb);
    }
    return valid;
}
bool DictSetKey(void* d, const char* key, int val) {
    if (!OkPtr(d)) return false;
    auto& api = GetApi();
    if (!api.runtime_invoke || !api.string_new) return false;
    void* cls = UnTag(api.object_class(d));
    void* mi = api.class_method ? api.class_method(cls, "set_Item", 2) : nullptr;
    if (!mi && api.class_methods) mi = FindMethodDeep(cls, "set_Item", 2);
    if (!mi) return false;
    void* s = api.string_new(key);
    if (!s) return false;
    void* args[2] = { s, &val };
    void* exc = nullptr;
    api.runtime_invoke(mi, d, args, &exc);
    return exc == nullptr;
}
void ApplyItemResources(bool on) {
    if (!on || !g_clsItemData || !g_fieldItemData) return;
    static uint32_t lastTick = 0;
    static bool firstLog = true;
    static void* ensuredData = nullptr;
    if (lastTick && (g_tick - lastTick) < 5) return;
    lastTick = g_tick;
    auto& api = GetApi();
    if (!api.field_static_get) return;
    void* data = nullptr;
    api.field_static_get(g_fieldItemData, &data);
    data = UnTag(data);
    if (!OkPtr(data)) return;
    void* cls = UnTag(api.object_class(data));
    if (!g_io.tried || g_io.cls != cls) {
        g_io.cls = cls; g_io.tried = true;
        g_io.materials = FieldOffDeep(cls, "materials");
        g_io.seeds = FieldOffDeep(cls, "seeds");
        g_io.token = FieldOffDeep(cls, "tokenTickets");
        g_io.special = FieldOffDeep(cls, "specialTickets");
        YLOGI(YTAG "ItemData off data=%p mat=%zu seeds=%zu token=%zu special=%zu", data, g_io.materials, g_io.seeds, g_io.token, g_io.special);
    }
    if (g_io.materials) {
        void* d = PtrAt(data, g_io.materials);
        int n = SetDictIntValues(d, "materials", firstLog, true);
        if (n >= 0 && ensuredData != data) {
            ensuredData = data;
            static const char* keys[] = {"material_gem","material_fish","material_bp_point","material_season_coin","material_combo_gun_spark_currency","material_ticket","material_rebornCard","material_jewelry_fragment","material_weapon_fragment_unidentified","material_ticket_bossrush","material_hopper_ticket","material_postman_upgrade","material_fertilize","material_plantpot_1","material_plantpot_2","material_plantpot_3","material_plantpot_4","material_cell","material_gear","material_wood","material_iron","material_battery","material_magic_red","material_magic_blue","material_magic_green","material_magic_purple","material_magic_black","material_magic_orange","material_season_treasure_box","material_season_treasure_box_1","material_season_treasure_box_2","material_season_treasure_box_3","material_season_ticket_treasure_box_2"};
            int okAdd = 0;
            for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
                int tv = (strcmp(keys[i], "material_gem") == 0) ? kGemsValue : kResValue;
                if (DictSetKey(d, keys[i], tv)) okAdd++;
            }
            YLOGI(YTAG "dict materials ensure keys %d/%zu cntAfter=%d", okAdd, sizeof(keys) / sizeof(keys[0]), ReadI32(d, g_dict.count));
        }
    }
    if (g_io.seeds) SetDictIntValues(PtrAt(data, g_io.seeds), "seeds", firstLog, false);
    if (g_io.token) SetDictIntValues(PtrAt(data, g_io.token), "tokenTickets", firstLog, false);
    if (g_io.special) SetDictIntValues(PtrAt(data, g_io.special), "specialTickets", firstLog, false);
    firstLog = false;
}

/* ---- ② 无敌 ---- */
void* g_invProxy = nullptr;
uint8_t g_invOrig = 0;
bool g_invOrigValid = false, g_invApplied = false;

void ApplyInv(bool on) {
    void* p = GetPlayer();
    if (!p || !g_po.proxy) return;
    void* proxy = PtrAt(p, g_po.proxy);
    if (!OkPtr(proxy)) return;
    auto& api = GetApi();
    void* pc = UnTag(api.object_class(proxy));
    if (!g_xo.ok || g_xo.cls != pc) ResolveProxyOff(pc);
    if (!g_xo.hitProtected) return;
    if (on) {
        if (g_invProxy != proxy || !g_invOrigValid) {
            g_invProxy = proxy;
            g_invOrig = ReadU8(proxy, g_xo.hitProtected);
            g_invOrigValid = true;
        }
        WriteU8(proxy, g_xo.hitProtected, 1);
        g_invApplied = true;
    } else if (g_invApplied) {
        if (g_invProxy == proxy && g_invOrigValid) {
            WriteU8(proxy, g_xo.hitProtected, g_invOrig);
        }
        g_invProxy = nullptr; g_invOrigValid = false; g_invApplied = false;
    }
}

/* ---- ③ 伤害倍率 / ⑥ 射速倍率 ---- */
constexpr int kMaxEntries = 128;
struct IntEntry { void* obj; int32_t orig; int32_t lastSet; };
IntEntry g_dmgE[kMaxEntries]; int g_dmgN = 0;
struct FltEntry { void* obj; float orig; float lastSet; size_t speedOff; void* anim; float origAnim; bool animValid; };
FltEntry g_spdE[kMaxEntries]; int g_spdN = 0;

IntEntry* FindEntry(IntEntry* arr, int* n, void* obj) {
    for (int i = 0; i < *n; i++) if (arr[i].obj == obj) return &arr[i];
    if (*n >= kMaxEntries) return nullptr;
    IntEntry* e = &arr[(*n)++];
    e->obj = obj; e->orig = 0; e->lastSet = 0;
    return e;
}
FltEntry* FindFlt(FltEntry* arr, int* n, void* obj) {
    for (int i = 0; i < *n; i++) if (arr[i].obj == obj) return &arr[i];
    if (*n >= kMaxEntries) return nullptr;
    FltEntry* e = &arr[(*n)++];
    e->obj = obj; e->orig = 0; e->lastSet = 0; e->speedOff = 0; e->anim = nullptr; e->origAnim = 0.f; e->animValid = false;
    return e;
}
void* CurrentWeapon() {
    void* p = GetPlayer();
    if (!p || !g_po.hand) return nullptr;
    auto& api = GetApi();
    void* hand = PtrAt(p, g_po.hand);
    if (!OkPtr(hand)) return nullptr;
    void* hcls = UnTag(api.object_class(hand));
    if (!g_ho.ok || g_ho.cls != hcls) ResolveHandOff(hcls);
    if (!g_ho.ok) return nullptr;
    void* w = PtrAt(hand, g_ho.frontWeapon);
    if (!OkPtr(w)) return nullptr;
    void* wcls = UnTag(api.object_class(w));
    if (!g_wo.ok || g_wo.cls != wcls) ResolveWeaponOff(wcls);
    return g_wo.ok ? w : nullptr;
}
void RestoreDamage() {
    if (!g_bo.ok) { g_dmgN = 0; return; }
    for (int i = 0; i < g_dmgN; i++) {
        void* b = g_dmgE[i].obj;
        if (!OkPtr(b)) continue;
        int32_t cur = ReadI32(b, g_bo.damage);
        if (cur == g_dmgE[i].lastSet) WriteI32(b, g_bo.damage, g_dmgE[i].orig);
    }
    g_dmgN = 0;
}
void RestoreFireRate() {
    for (int i = 0; i < g_spdN; i++) {
        void* w = g_spdE[i].obj;
        if (!OkPtr(w)) continue;
        size_t off = g_spdE[i].speedOff ? g_spdE[i].speedOff : g_wo.speed;
        if (off) {
            float cur = ReadF32(w, off);
            if (fabsf(cur - g_spdE[i].lastSet) < 1e-4f) WriteF32(w, off, g_spdE[i].orig);
        }
        if (g_spdE[i].animValid && g_spdE[i].anim && OkPtr(g_spdE[i].anim)) {
            AnimSetSpeed(g_spdE[i].anim, g_spdE[i].origAnim);
        }
    }
    g_spdN = 0;
}
void ApplyWeaponMods(int dmgMul, int fireMul) {
    if (fireMul <= 1) RestoreFireRate();
    if (dmgMul <= 1) RestoreDamage();
    void* w = CurrentWeapon();
    if (!w) return;
    auto& api = GetApi();
    if (dmgMul > 1 && g_wo.bullets) {
        void* list = PtrAt(w, g_wo.bullets);
        if (OkPtr(list)) {
            void* lcls = UnTag(api.object_class(list));
            size_t io = 0, so = 0;
            if (GetListOff(lcls, &io, &so)) {
                int n = ReadI32(list, so);
                for (int i = 0; i < n && i < 16; i++) {
                    void* b = ListItemOf(list, i);
                    if (!OkPtr(b)) continue;
                    void* bcls = UnTag(api.object_class(b));
                    if (!g_bo.ok || g_bo.cls != bcls) ResolveBulletOff(bcls);
                    if (!g_bo.ok) continue;
                    int32_t cur = ReadI32(b, g_bo.damage);
                    IntEntry* e = FindEntry(g_dmgE, &g_dmgN, b);
                    if (!e) continue;
                    if (e->lastSet == 0 && e->orig == 0) { e->orig = cur; }
                    else if (cur != e->lastSet) { e->orig = cur; }
                    int32_t nv = (int32_t)lround((double)e->orig * dmgMul);
                    if (nv < e->orig) nv = e->orig;
                    WriteI32(b, g_bo.damage, nv);
                    e->lastSet = nv;
                }
            }
        }
    }
    if (fireMul > 1 && g_wo.speed) {
        float cur = ReadF32(w, g_wo.speed);
        FltEntry* e = FindFlt(g_spdE, &g_spdN, w);
        if (e) {
            if (!e->speedOff) e->speedOff = g_wo.speed;
            void* anim = g_wo.anim ? PtrAt(w, g_wo.anim) : nullptr;
            if (e->anim != anim) { e->anim = anim; e->animValid = false; e->origAnim = 0.f; }
            if (!e->animValid && OkPtr(anim)) {
                float sp = 0.f;
                if (AnimGetSpeed(anim, &sp)) {
                    e->origAnim = sp; e->animValid = true;
                    YLOGI(YTAG "anim speed captured w=%p anim=%p sp=%.3f", w, anim, sp);
                } else {
                    static bool once = false;
                    if (!once) { once = true; YLOGW(YTAG "Animator.get_speed failed anim=%p", anim); }
                }
            }
            if (e->lastSet == 0.0f && e->orig == 0.0f) { e->orig = cur; }
            else if (fabsf(cur - e->lastSet) > 1e-4f) { e->orig = cur; }
            float nv = e->orig * (float)fireMul;
            if (fabsf(cur - nv) > 1e-4f) WriteF32(w, g_wo.speed, nv);
            e->lastSet = nv;
            if (e->animValid && OkPtr(anim)) AnimSetSpeed(anim, e->origAnim * (float)fireMul);
        }
    }
}

/* ---- ④ 无限技能 ---- */
struct SkillEntry { void* obj; int32_t origCount; };
SkillEntry g_skE[16]; int g_skN = 0;
void* g_skillListObj = nullptr;
void* g_skillPlayer = nullptr;
float g_skillOrigTime = 0.f;
bool g_skillTimeApplied = false, g_skillApplied = false;

void RestoreSkills(void* p) {
    auto& api = GetApi();
    if (p && g_skillTimeApplied && g_skillPlayer && g_po.proxy) {
        void* proxy = PtrAt(p, g_po.proxy);
        if (OkPtr(proxy) && g_xo.client) {
            void* client = PtrAt(proxy, g_xo.client);
            if (client == g_skillPlayer && g_ro.ok) {
                WriteF32(client, g_ro.thisSkillTime, g_skillOrigTime);
            }
        }
    }
    if (p && g_skillListObj) {
        void* list = PtrAt(p, g_po.skills);
        if (list == g_skillListObj) {
            for (int i = 0; i < g_skN; i++) {
                void* si = g_skE[i].obj;
                if (!OkPtr(si)) continue;
                void* sc = UnTag(api.object_class(si));
                if (g_so.ok && g_so.cls == sc) WriteI32(si, g_so.count, g_skE[i].origCount);
            }
        }
    }
    g_skN = 0; g_skillListObj = nullptr; g_skillPlayer = nullptr;
    g_skillTimeApplied = false; g_skillApplied = false;
}

void ApplySkills(bool on) {
    void* p = GetPlayer();
    if (!p) return;
    if (!on) {
        if (g_skillApplied) RestoreSkills(p);
        return;
    }
    auto& api = GetApi();
    if (!g_po.skills) return;
    void* list = PtrAt(p, g_po.skills);
    if (!OkPtr(list)) return;
    void* lcls = UnTag(api.object_class(list));
    size_t io = 0, so = 0;
    if (!GetListOff(lcls, &io, &so)) return;
    int n = ReadI32(list, so);
    if (n <= 0 || n > 16) return;
    g_skillListObj = list;
    int curIdx = g_po.skillIndex ? ReadI32(p, g_po.skillIndex) : 0;
    void* curSk = nullptr;
    for (int i = 0; i < n; i++) {
        void* si = ListItemOf(list, i);
        if (!OkPtr(si)) continue;
        void* sc = UnTag(api.object_class(si));
        if (!g_so.ok || g_so.cls != sc) ResolveSkillOff(sc);
        if (!g_so.ok) continue;
        int32_t maxc = ReadI32(si, g_so.maxCount);
        if (maxc < 1 || maxc > 999) continue;
        bool found = false;
        for (int j = 0; j < g_skN; j++) if (g_skE[j].obj == si) { found = true; break; }
        if (!found && g_skN < 16) {
            g_skE[g_skN].obj = si;
            g_skE[g_skN].origCount = ReadI32(si, g_so.count);
            g_skN++;
        }
        WriteI32(si, g_so.count, maxc);
        if (g_so.time) WriteF32(si, g_so.time, 0.f);
        if (i == curIdx) curSk = si;
    }
    if (!curSk) curSk = ListItemOf(list, 0);
    if (curSk && g_so.ok && g_po.proxy) {
        void* proxy = PtrAt(p, g_po.proxy);
        if (OkPtr(proxy)) {
            void* pc = UnTag(api.object_class(proxy));
            if (!g_xo.ok || g_xo.cls != pc) ResolveProxyOff(pc);
            if (g_xo.client) {
                void* client = PtrAt(proxy, g_xo.client);
                if (OkPtr(client)) {
                    void* rc = UnTag(api.object_class(client));
                    if (!g_ro.ok || g_ro.cls != rc) ResolveRpOff(rc);
                    if (g_ro.ok) {
                        if (g_skillPlayer != client) {
                            g_skillPlayer = client;
                            g_skillOrigTime = ReadF32(client, g_ro.thisSkillTime);
                        }
                        float base = g_so.baseCooldown ? ReadF32(curSk, g_so.baseCooldown) : 0.f;
                        float sh = g_so.skillHaste ? ReadF32(curSk, g_so.skillHaste) : 0.f;
                        float rh = g_so.skillRealHaste ? ReadF32(curSk, g_so.skillRealHaste) : 0.f;
                        float cd = (sh >= 0.f) ? base / (1.f + sh / 100.f) : base * (1.f - sh / 100.f);
                        if (rh < 0.f) rh = 0.f; if (rh > 90.f) rh = 90.f;
                        cd = cd * (1.f - rh / 100.f); if (cd < 0.f) cd = 0.f;
                        WriteF32(client, g_ro.thisSkillTime, cd + 0.5f);
                        g_skillTimeApplied = true;
                    }
                }
            }
        }
    }
    g_skillApplied = true;
}

/* ---- ⑤ 移速倍率（直接写 RoleAttributeValue<float>._baseValue + _dirty） ---- */
void* g_speedObj = nullptr;
float g_speedOrigBase = 0.f;
int g_speedAppliedMul = 1;

void ApplySpeed(int mul) {
    void* p = GetPlayer();
    if (!p || !g_po.proxy) return;
    auto& api = GetApi();
    void* proxy = PtrAt(p, g_po.proxy);
    if (!OkPtr(proxy)) return;
    void* pc = UnTag(api.object_class(proxy));
    if (!g_xo.ok || g_xo.cls != pc) ResolveProxyOff(pc);
    if (!g_xo.speedValue) return;
    void* sv = PtrAt(proxy, g_xo.speedValue);
    if (mul <= 1) {
        if (g_speedAppliedMul > 1 && g_speedObj && g_vo.ok) {
            if (OkPtr(g_speedObj) && g_speedObj == sv) {
                WriteF32(g_speedObj, g_vo.base, g_speedOrigBase);
                WriteU8(g_speedObj, g_vo.dirty, 1);
            }
        }
        g_speedObj = nullptr; g_speedAppliedMul = 1; g_speedOrigBase = 0.f;
        return;
    }
    if (!OkPtr(sv)) return;
    void* sc = UnTag(api.object_class(sv));
    if (!g_vo.ok || g_vo.cls != sc) ResolveSpeedOff(sc);
    if (!g_vo.ok) return;
    if (g_speedObj != sv) {
        g_speedObj = sv;
        g_speedOrigBase = ReadF32(sv, g_vo.base);
        g_speedAppliedMul = 1;
    }
    if (!(g_speedOrigBase > 0.05f && g_speedOrigBase < 100.f)) return;
    WriteF32(sv, g_vo.base, g_speedOrigBase * (float)mul);
    WriteU8(sv, g_vo.dirty, 1);
    g_speedAppliedMul = mul;
}

void RestoreAll() {
    ApplyGems(false);
    ApplyInv(false);
    ApplySkills(false);
    ApplySpeed(1);
    RestoreDamage();
    RestoreFireRate();
}

inline int ClampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

} // namespace

/* ================================================================
 *  8.9.0 热更 DLL 自检绕过（2026-12-28）
 *  RGScript.Util.LifeCycle.VerifyRealNameState.V14() 是 V0/V4/V11 的 Android 平台总开关；
 *  下载的热更 DLL（files/hotfix/<md5>.dll）里 V14 返回 true 会触发
 *  SignatureSelfCheck（直读 APK 签名块证书）→「非法包体」。热更文件有 MD5 校验，改磁盘会被
 *  重新下载覆盖；这里仿汉克旅店走「加载边界改字节」：hook AOT System.Reflection.Assembly.Load(byte[])，
 *  收到的 byte[] 若为 MZ 热更程序集，按 V14 的 IL 结构扫描定位后原地把首字节改成 ldc.i4.0;ret
 *  （27 字节 codeSize 不变，余下 NOP）→ V14() 恒 false → 不再触发自检。
 *
 *  2026-12-28 晚复发：官方热更更新为 cabeb7a6…（31,110,656 B）。V14 源码逻辑不变，但两个 call
 *  的 metadata token 与文件偏移都变了（旧 2fbeb15c… 31,086,080 B @0x87279f → 新包 @0x87542f），
 *  旧的固定长度+偏移条件必然漏过。现按结构扫描（3 个 call 的 4 字节 token 通配，其余操作码/
 *  常量逐字节比对）；同一结构在旧包（0x87279f）与新包（0x87542f）内均唯一命中。
 * ================================================================ */
static const uint8_t  kV14Pattern[27] = { 0x28,0xEE,0xEE,0xEE,0xEE,0x1f,0x0b,0x33,0x10,0x28,0xEE,0xEE,0xEE,0xEE,0x2d,0x09,0x28,0xEE,0xEE,0xEE,0xEE,0x16,0xfe,0x01,0x2a,0x16,0x2a };
static const uint8_t  kV14Patched[27] = { 0x16,0x2a,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };

static bool V14ILMatchAt(const uint8_t* p) {
    for (int i = 0; i < (int)sizeof(kV14Pattern); ++i) {
        if (kV14Pattern[i] != 0xEE && p[i] != kV14Pattern[i]) return false;
    }
    return true;
}

/* 返回 V14 IL 文件偏移；未找到返回 0；出现多个候选返回 0xFFFFFFFF。 */
static uint32_t FindV14IL(const uint8_t* data, uint32_t len) {
    if (len < sizeof(kV14Pattern)) return 0;
    uint32_t hit = 0;
    int count = 0;
    for (uint32_t off = 1; off + sizeof(kV14Pattern) <= len; ++off) {
        if (data[off] != 0x28 || data[off + 5] != 0x1f || data[off + 6] != 0x0b) continue;
        if (!V14ILMatchAt(data + off)) continue;
        ++count;
        hit = off;
        if (count > 1) return 0xFFFFFFFFu;
    }
    return hit;
}

typedef void* (*AsmLoadBytes_t)(void* rawAssembly, const void* method);
typedef int (*TypeGetType_t)(void* type);
static AsmLoadBytes_t g_origAsmLoad = nullptr;
static TypeGetType_t g_typeGetType = nullptr;
static std::atomic<bool> g_asmHookDone{false};
static std::atomic<bool> g_asmHookTried{false};

static void* HookAssemblyLoad(void* rawAssembly, const void* method) {
    AsmLoadBytes_t orig = g_origAsmLoad;
    if (!orig) return nullptr;
    if (rawAssembly) {
        const int64_t len = *(const int64_t*)((const char*)rawAssembly + 0x18);
        const uint8_t* data = (const uint8_t*)rawAssembly + 0x20;
        if (len > 2 && len < 200 * 1024 * 1024 && data[0] == 'M' && data[1] == 'Z') {
            YLOGI(YTAG "Assembly.Load(byte[]) len=%lld MZ", (long long)len);
            if (len >= 1024 * 1024) {
                uint32_t off = FindV14IL(data, (uint32_t)len);
                if (off != 0 && off != 0xFFFFFFFFu) {
                    if (memcmp(data + off, kV14Patched, sizeof(kV14Patched)) == 0) {
                        YLOGI(YTAG "hotfix V14 already false (len=%lld off=0x%x)", (long long)len, off);
                    } else {
                        memcpy((void*)(data + off), kV14Patched, sizeof(kV14Patched));
                        YLOGI(YTAG "hotfix V14 patched -> false (len=%lld off=0x%x)", (long long)len, off);
                    }
                } else if (off == 0xFFFFFFFFu) {
                    YLOGW(YTAG "hotfix V14 pattern ambiguous (len=%lld) - skip", (long long)len);
                } else if (len >= 5 * 1024 * 1024) {
                    YLOGW(YTAG "hotfix V14 pattern not found (new build?) len=%lld", (long long)len);
                }
            }
        }
    }
    return orig(rawAssembly, method);
}

static void InstallHotfixAssemblyHook() {
    if (g_asmHookDone.load() || g_asmHookTried.exchange(true)) return;
    auto& api = GetApi();
    if (!api.ready) { g_asmHookTried.store(false); return; }
    if (!g_typeGetType) g_typeGetType = (TypeGetType_t)Il2Cpp::ResolveExport("il2cpp_type_get_type");
    void* corlib = api.GetCorlib();
    if (!corlib || !g_typeGetType) { YLOGW(YTAG "hook: corlib/type_get_type unavailable"); return; }
    void* klass = api.ClassFromName(corlib, "System.Reflection", "Assembly");
    if (!klass) { YLOGW(YTAG "hook: System.Reflection.Assembly not found"); return; }
    void* mi = nullptr;
    if (api.class_methods && api.method_get_name && api.method_param && api.method_param_count) {
        void* iter = nullptr;
        while (void* m = api.class_methods(klass, &iter)) {
            const char* mn = api.method_get_name(m);
            if (!mn || strcmp(mn, "Load") != 0) continue;
            if ((int)api.method_param_count(m) != 1) continue;
            void* pt = api.method_param(m, 0);
            if (pt && g_typeGetType(pt) == 0x1d /* SZARRAY = byte[] */) { mi = m; break; }
        }
    }
    if (!mi) { YLOGW(YTAG "hook: Assembly.Load(byte[]) not found"); return; }
    void* target = *(void**)mi;
    /* 注：LDPlayer/houdini 下 arm64 的 libil2cpp 映射只有 r--p / rw-p（没有 x 位），
     * IsExecutableRange 恒 false —— 与阿瑞斯病毒在雷电2 上用 DobbyHook 直钩 libil2cpp RVA
     * 的既有实证一致；这里改判可读范围即可（DobbyHook 自己会 mprotect）。 */
    if (!target || !Il2Cpp::IsReadableRange((uintptr_t)target, 16)) {
        YLOGW(YTAG "hook: methodPointer %p not readable", target);
        g_asmHookTried.store(false);
        return;
    }
    void* origPtr = nullptr;
    if (DobbyHook(target, (void*)HookAssemblyLoad, &origPtr) != 0 || !origPtr) {
        YLOGW(YTAG "hook: DobbyHook failed @%p", target);
        return;
    }
    g_origAsmLoad = (AsmLoadBytes_t)origPtr;
    g_asmHookDone.store(true);
    YLOGI(YTAG "hook: Assembly.Load(byte[]) installed mi=%p target=%p orig=%p", mi, target, origPtr);
}

static bool LibMapped(const char* name) {
    /* 2026-12-28：LDPlayer arm64/libhoudini 下 dlopen("libil2cpp.so", RTLD_NOLOAD) 在 App 的
     * 链接命名空间里永远返回 null（worker 实测一直 waiting libil2cpp mapped），改扫
     * /proc/self/maps 判定是否已映射，再走 xdl_open（dl_iterate_phdr）解析符号。 */
    FILE* f = fopen("/proc/self/maps", "r");
    if (f) {
        char line[512]; bool found = false;
        while (fgets(line, sizeof(line), f)) {
            if (strstr(line, name)) { found = true; break; }
        }
        fclose(f);
        if (found) return true;
    }
    void* h = dlopen(name, RTLD_NOW | RTLD_NOLOAD);
    if (!h) return false;
    dlclose(h);
    return true;
}

bool Yqqs_TryInit(JavaVM* vm) {
    if (vm) g_vm = vm;
    if (g_libReady.load()) return true;
    if (!LibMapped(kLib)) return false;
    auto& api = GetApi();
    if (!api.ready && !api.Load(kLib)) return false;
    if (!g_managedCtxOk && api.thread_attach && api.domain_get) {
        void* dom = api.Domain();
        if (dom) {
            void* th = api.thread_attach(dom);
            if (th) g_managedCtxOk = true;
        }
    }
    if (!g_managedCtxOk) {
        static int tries = 0;
        if ((++tries % 5) == 1) YLOGW(YTAG "managed ctx not ready (api thread_attach=%p domain_get=%p)", (void*)api.thread_attach, (void*)api.domain_get);
        return false;
    }
    g_libReady.store(true);
    YLOGI(YTAG "lib ready managedCtx=1");
    InstallHotfixAssemblyHook();
    return true;
}
bool Yqqs_IsReady() { return g_libReady.load(); }

static void FaultLog(uint32_t& last, const char* what) {
    if (last == 0 || (g_tick - last) > 25) { last = g_tick; YLOGW(YTAG "%s fault (recovered)", what); }
}

static void Yqqs_Tick() {
    if (!g_libReady.load()) return;
    if (!g_managedCtxOk) return;
    ++g_tick;

    bool res = g_res.load() && !IsUnavailable(FB_RES);
    bool inv = g_inv.load() && !IsUnavailable(FB_INV);
    bool skill = g_skill.load() && !IsUnavailable(FB_SKILL);
    int dmg = IsUnavailable(FB_DMG) ? 1 : g_dmg.load();
    int mspeed = IsUnavailable(FB_MSPEED) ? 1 : g_mspeed.load();
    int fspeed = IsUnavailable(FB_FSPEED) ? 1 : g_fspeed.load();

    bool any = res || inv || skill || dmg > 1 || mspeed > 1 || fspeed > 1;
    static bool lastAny = false;
    if (!any) {
        if (lastAny) Il2Cpp::SafeProbe([&]() -> bool { RestoreAll(); return true; });
        lastAny = false;
        return;
    }
    lastAny = true;

    /* 无限资源的 SharedPreferences 部分不依赖 IL2CPP，先于玩家链执行。 */
    ApplyGems(res);
    if (!EnsureClasses()) return;
    if (!g_animApi.tried) EnsureAnimApi();

    if (res) {
        if (!Il2Cpp::SafeProbe([&]() -> bool { ApplyItemResources(true); return true; })) {
            static uint32_t lastResFault = 0; FaultLog(lastResFault, "ApplyItemResources");
        }
    }

    void* p = GetPlayer();
    if (!p) {
        static bool warned = false;
        if (!warned) { warned = true; YLOGI(YTAG "waiting local player (RGGameSceneManager.baseController)"); }
        return;
    }

    if (!Il2Cpp::SafeProbe([&]() -> bool { ApplySpeed(mspeed); return true; })) { static uint32_t l = 0; FaultLog(l, "ApplySpeed"); }
    if (!Il2Cpp::SafeProbe([&]() -> bool { ApplyInv(inv); return true; })) { static uint32_t l = 0; FaultLog(l, "ApplyInv"); }
    if (!Il2Cpp::SafeProbe([&]() -> bool { ApplySkills(skill); return true; })) { static uint32_t l = 0; FaultLog(l, "ApplySkills"); }
    if (dmg > 1 || fspeed > 1) {
        if (!Il2Cpp::SafeProbe([&]() -> bool { ApplyWeaponMods(dmg, fspeed); return true; })) { static uint32_t l = 0; FaultLog(l, "ApplyWeaponMods"); }
    } else {
        Il2Cpp::SafeProbe([&]() -> bool { RestoreDamage(); RestoreFireRate(); return true; });
    }
}

void Yqqs_ForceClear() {
    g_res.store(false); g_inv.store(false); g_skill.store(false);
    g_dmg.store(1); g_mspeed.store(1); g_fspeed.store(1);
    if (g_classesReady && g_managedCtxOk) {
        Il2Cpp::SafeProbe([&]() -> bool { RestoreAll(); return true; });
    }
}

static std::atomic<bool> g_workerStarted{false};
static void* YqqsWorker(void*) {
    YLOGI(YTAG "worker: start");
    int w = 0;
    while (!LibMapped(kLib)) { if ((w++ % 25) == 0) YLOGW(YTAG "worker: waiting libil2cpp mapped"); usleep(200000); }
    YLOGI(YTAG "worker: libil2cpp mapped");
    usleep(3000000);
    int f = 0;
    while (true) {
        if (!g_libReady.load()) {
            if (!Yqqs_TryInit(nullptr)) { if ((++f % 5) == 1) YLOGW(YTAG "worker: TryInit not ready (#%d)", f); usleep(1000000); continue; }
        }
        Yqqs_Tick();
        usleep(200000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)reserved;
    g_vm = vm;
    bool expect = false;
    if (g_workerStarted.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, YqqsWorker, nullptr) == 0) pthread_detach(th);
    }
    YLOGI(YTAG "hook so loaded (new mod-menu private hook, 8.9.0)");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_yqqs_YqqsHooks_nativeSync(JNIEnv*, jclass, jint res, jint dmg, jint inv, jint skill, jint mspeed, jint fspeed) {
    int d = ClampInt(dmg, 1, 100);
    int m = ClampInt(mspeed, 1, 3);
    int f = ClampInt(fspeed, 1, 10);
    g_res.store(res != 0);
    g_dmg.store(d);
    g_inv.store(inv != 0);
    g_skill.store(skill != 0);
    g_mspeed.store(m);
    g_fspeed.store(f);
    YLOGI(YTAG "state res=%d dmg=%d inv=%d skill=%d mspeed=%d fspeed=%d",
           res != 0 ? 1 : 0, d, inv != 0 ? 1 : 0, skill != 0 ? 1 : 0, m, f);
}

extern "C" JNIEXPORT jint JNICALL
Java_com_starry_magic_yqqs_YqqsHooks_nativeUnavailableMask(JNIEnv*, jclass) {
    return (jint)g_unavailMask.load();
}
