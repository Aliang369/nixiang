// ============================================================================
// 苍翼：混沌效应 1.1.8 (com.actgames.bbee) — 星光版 cyhdxy 私有 native bridge
// libcyhdxy_hook.so：8 个原玩法 hook + 4 个 PuerTS 加载/开关 hook，共 12 个 hook。
// 无限兑换点内联意识训练（Coin=5）与探索（DataPoint=13）权威链；仅依赖官方 libil2cpp.so，不携带 WB 壳。
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

#include "dobby.h"

#define CY_LOG "Cyhdxy"
#define TPL_LOG "[Cyhdxy]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, CY_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, CY_LOG, __VA_ARGS__)

static const char* kTargetLib = "libil2cpp.so";

// ---- 抓点 RVA（官方 1.1.8 libil2cpp.so sha256 ba52d12c...） ----
static constexpr uintptr_t RVA_DEAL_DAMAGE      = 0x4615d38;
static constexpr uintptr_t RVA_CHANGE_HP_BY     = 0x45736f8;
static constexpr uintptr_t RVA_DO_UPDATE        = 0x4631760;
static constexpr uintptr_t RVA_CHANGE_MP_BY     = 0x4575608;
static constexpr uintptr_t RVA_GET_MP           = 0x45744bc;
static constexpr uintptr_t RVA_UPDATE_TIMING    = 0x45941b4;
static constexpr uintptr_t RVA_DELTA_MOVE       = 0x45677bc;
static constexpr uintptr_t RVA_ACTOR_HIT_ACTOR  = 0x464edd4;

// ---- dump.cs 字段偏移（官方 1.1.8 同版本 metadata） ----
static constexpr size_t OFF_FACTION              = 0x108;
static constexpr size_t OFF_ATTR                 = 0x70;
static constexpr size_t OFF_IS_DEAD              = 0x17c;
static constexpr size_t OFF_ATTR_HP              = 0x50;
static constexpr size_t OFF_BATTLE_PLAYER_MGR    = 0x50;
static constexpr size_t OFF_BATTLE_PLAYER_SELF   = 0x58;
static constexpr size_t OFF_PLAYER_MGR_ACTORLIST = 0x18;
static constexpr size_t OFF_LIST_ITEMS           = 0x10;
static constexpr size_t OFF_LIST_SIZE            = 0x18;
static constexpr size_t OFF_SKILL_CD_REMAIN      = 0x40;
static constexpr size_t OFF_SKILL_MUTE_REMAIN    = 0x54;
static constexpr size_t OFF_HP_LOSS_HP_DELTA     = 0x0c;
static constexpr size_t OFF_OWNER                = 0x10;
static constexpr int FACTION_PLAYER              = 1;
static constexpr int64_t FP_9999                 = 0x270f00000000LL;

// 菜单宿主关闭时回到中性状态；菜单打开后由 CyhdxyHooks.applyState 下发默认值。
static std::atomic<int> g_dmg{1};
static std::atomic<int> g_inv{0};
static std::atomic<int> g_infMp{0};
static std::atomic<int> g_infCd{0};
static std::atomic<int> g_atkSpeed{1};
static std::atomic<int> g_moveSpeed{1};
static std::atomic<int> g_fullScreen{0};
static std::atomic<int> g_infiniteDataPoint{0};

static std::atomic<bool> g_hooksInstalled{false};
static std::atomic<int> g_installedCount{0};
static std::atomic<uint64_t> g_fullScreenCalls{0};
static std::atomic<uint64_t> g_dpGateHits{0};
static std::atomic<int> g_diagFullScreen{0};
static std::mutex g_installMutex;
static thread_local bool t_inFullScreenLoop = false;

static int64_t (*g_origDealDamage)(void*, const void*) = nullptr;
static void (*g_origChangeHPBy)(void*, int64_t) = nullptr;
static void (*g_origDoUpdate)(void*, int64_t) = nullptr;
static void (*g_origChangeMPBy)(void*, int64_t, int) = nullptr;
static int64_t (*g_origGetMP)(void*, int) = nullptr;
static void (*g_origUpdateTiming)(void*, uintptr_t, int64_t, int64_t, int64_t, int64_t, int64_t) = nullptr;
static bool (*g_origDeltaMoveByInput)(void*, int64_t, int64_t, int64_t, int64_t, int64_t, uintptr_t) = nullptr;
static bool (*g_origActorHitActor)(void*, void*, void*, void*, void*, void*, void*, int64_t) = nullptr;
static void* (*g_origGetAssetBundleFile)(void*, void*, void*) = nullptr;
static void* (*g_origDevReadFile)(void*, void*, void*) = nullptr;
static void* (*g_origDefaultReadFile)(void*, void*, void*) = nullptr;
static bool (*g_origIsNull)(void*) = nullptr;
using il2cpp_string_new_utf16_t = void* (*)(const uint16_t*, int32_t);
static il2cpp_string_new_utf16_t g_stringNewUtf16 = nullptr;
static std::atomic<int> g_explorePatchMask{0};
static std::atomic<void*> g_stringClass{nullptr};
static std::atomic<int> g_stringClassFailed{0};

// ---- IL2CPP API（用于解析 BattleBase.<Cur>k__BackingField） ----
using il2cpp_domain_get_t = void* (*)();
using il2cpp_domain_get_assemblies_t = void* (*)(void*, size_t*);
using il2cpp_assembly_get_image_t = void* (*)(void*);
using il2cpp_class_from_name_t = void* (*)(void*, const char*, const char*);
using il2cpp_class_get_field_from_name_t = void* (*)(void*, const char*);
using il2cpp_field_static_get_value_t = void (*)(void*, void*);

static il2cpp_domain_get_t g_domainGet = nullptr;
static il2cpp_domain_get_assemblies_t g_domainGetAssemblies = nullptr;
static il2cpp_assembly_get_image_t g_assemblyGetImage = nullptr;
static il2cpp_class_from_name_t g_classFromName = nullptr;
static il2cpp_class_get_field_from_name_t g_classGetFieldFromName = nullptr;
static il2cpp_field_static_get_value_t g_fieldStaticGetValue = nullptr;
static std::atomic<void*> g_curField{nullptr};
static std::atomic<int> g_curFieldResolveFailed{0};
static std::mutex g_curResolveMutex;

static inline void* U(void* p) {
    return reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(p) & 0x00ffffffffffffffULL);
}

static inline uint8_t* UB(void* p) {
    return reinterpret_cast<uint8_t*>(U(p));
}

static int64_t SafeMulInt(int64_t value, int multiplier) {
    int64_t out = 0;
    if (__builtin_mul_overflow(value, static_cast<int64_t>(multiplier), &out)) {
        return value >= 0 ? std::numeric_limits<int64_t>::max()
                          : std::numeric_limits<int64_t>::min();
    }
    return out;
}

static void* ResolveBattleBaseCurField() {
    void* cached = g_curField.load(std::memory_order_acquire);
    if (cached) return cached;
    if (g_curFieldResolveFailed.load(std::memory_order_acquire)) return nullptr;
    std::lock_guard<std::mutex> lk(g_curResolveMutex);
    cached = g_curField.load(std::memory_order_acquire);
    if (cached) return cached;
    if (g_curFieldResolveFailed.load(std::memory_order_acquire)) return nullptr;
    if (!g_domainGet || !g_domainGetAssemblies || !g_assemblyGetImage ||
        !g_classFromName || !g_classGetFieldFromName) {
        return nullptr;
    }
    void* domain = g_domainGet();
    if (!domain) return nullptr;
    size_t count = 0;
    void** assemblies = reinterpret_cast<void**>(g_domainGetAssemblies(domain, &count));
    if (!assemblies || count == 0) return nullptr;
    for (size_t i = 0; i < count && i < 4096; ++i) {
        void* assembly = U(assemblies[i]);
        if (!assembly) continue;
        void* image = U(g_assemblyGetImage(assembly));
        if (!image) continue;
        void* klass = g_classFromName(image, "GamePlay", "BattleBase");
        if (!klass) continue;
        void* field = g_classGetFieldFromName(klass, "<Cur>k__BackingField");
        if (!field) field = g_classGetFieldFromName(klass, "Cur");
        if (field) {
            g_curField.store(field, std::memory_order_release);
            LOGI(TPL_LOG " resolved BattleBase.Cur field=%p assembly_index=%zu", field, i);
            return field;
        }
    }
    g_curFieldResolveFailed.store(1, std::memory_order_release);
    LOGW(TPL_LOG " BattleBase.Cur field not found across %zu assemblies", count);
    return nullptr;
}

static void* GetBattleBaseCur() {
    void* field = g_curField.load(std::memory_order_acquire);
    if (!field) field = ResolveBattleBaseCurField();
    if (!field || !g_fieldStaticGetValue) return nullptr;
    void* cur = nullptr;
    g_fieldStaticGetValue(field, &cur);
    return U(cur);
}

static void* GetPlayerSelf() {
    void* battle = GetBattleBaseCur();
    if (!battle) return nullptr;
    void* self = nullptr;
    std::memcpy(&self, UB(battle) + OFF_BATTLE_PLAYER_SELF, sizeof(self));
    return U(self);
}

// 直接比较（ActorBase / PlayerObj 本对象）
static bool IsPlayerActor(void* obj) {
    void* self = GetPlayerSelf();
    return self != nullptr && U(obj) == self;
}

// 组件一层 Owner（ActorAttrMgr / ActorTiming / ActionMgr，Owner 都在 +0x10）
static bool IsPlayerOwned1(void* obj) {
    void* self = GetPlayerSelf();
    if (!self || !obj) return false;
    void* owner = nullptr;
    std::memcpy(&owner, UB(obj) + OFF_OWNER, sizeof(owner));
    return U(owner) == self;
}

// PlayerSkillChain.Owner(PlayerSkillMgr) -> PlayerSkillMgr.Owner(PlayerObj)
static bool IsPlayerOwned2(void* obj) {
    void* self = GetPlayerSelf();
    if (!self || !obj) return false;
    void* owner1 = nullptr;
    std::memcpy(&owner1, UB(obj) + OFF_OWNER, sizeof(owner1));
    owner1 = U(owner1);
    if (!owner1) return false;
    void* owner2 = nullptr;
    std::memcpy(&owner2, UB(owner1) + OFF_OWNER, sizeof(owner2));
    return U(owner2) == self;
}

static int64_t HookDealDamage(void* self, const void* hpLoss) {
    if (!self || !hpLoss) return g_origDealDamage ? g_origDealDamage(self, hpLoss) : 0;
    if (g_inv.load(std::memory_order_relaxed) >= 1 && IsPlayerActor(self)) {
        return 0;
    }
    int dmg = g_dmg.load(std::memory_order_relaxed);
    if (dmg >= 2) {
        int targetFaction = 0;
        std::memcpy(&targetFaction, UB(self) + OFF_FACTION, sizeof(targetFaction));
        void* attacker = nullptr;
        std::memcpy(&attacker, reinterpret_cast<const uint8_t*>(hpLoss), sizeof(attacker));
        attacker = U(attacker);
        if (targetFaction != FACTION_PLAYER && attacker != U(self) && attacker) {
            int attackerFaction = 0;
            std::memcpy(&attackerFaction, UB(attacker) + OFF_FACTION, sizeof(attackerFaction));
            if (attackerFaction == FACTION_PLAYER) {
                uint8_t copy[24];
                std::memcpy(copy, hpLoss, sizeof(copy));
                int64_t hpDelta = 0;
                std::memcpy(&hpDelta, copy + OFF_HP_LOSS_HP_DELTA, sizeof(hpDelta));
                int mult = dmg > 100 ? 100 : dmg;
                int64_t scaled = SafeMulInt(hpDelta, mult);
                std::memcpy(copy + OFF_HP_LOSS_HP_DELTA, &scaled, sizeof(scaled));
                if (g_origDealDamage) return g_origDealDamage(self, copy);
                return 0;
            }
        }
    }
    return g_origDealDamage ? g_origDealDamage(self, hpLoss) : 0;
}

static void HookChangeHPBy(void* self, int64_t delta) {
    if (self && (static_cast<uint64_t>(delta) >> 63) != 0 &&
        g_inv.load(std::memory_order_relaxed) >= 1 && IsPlayerOwned1(self)) {
        return;
    }
    if (g_origChangeHPBy) g_origChangeHPBy(self, delta);
}

static void HookDoUpdate(void* self, int64_t dt) {
    if (self && g_infCd.load(std::memory_order_relaxed) >= 1 && IsPlayerOwned2(self)) {
        std::memset(UB(self) + OFF_SKILL_CD_REMAIN, 0, sizeof(int64_t));
        std::memset(UB(self) + OFF_SKILL_MUTE_REMAIN, 0, sizeof(int64_t));
    }
    if (g_origDoUpdate) g_origDoUpdate(self, dt);
}

static void HookChangeMPBy(void* self, int64_t delta, int slot) {
    if (self && (static_cast<uint64_t>(delta) >> 63) != 0 &&
        g_infMp.load(std::memory_order_relaxed) >= 1 && IsPlayerOwned1(self)) {
        return;
    }
    if (g_origChangeMPBy) g_origChangeMPBy(self, delta, slot);
}

static int64_t HookGetMP(void* self, int order) {
    if (self && g_infMp.load(std::memory_order_relaxed) >= 1 && order <= 0xC &&
        IsPlayerOwned1(self)) {
        return FP_9999;
    }
    return g_origGetMP ? g_origGetMP(self, order) : 0;
}

static void HookUpdateTiming(void* self, uintptr_t time, int64_t actionTimeScaleMul,
                             int64_t activeActionTimeScaleAdd, int64_t activeMotionTimeScaleAdd,
                             int64_t passiveActionTimeScaleAdd, int64_t passiveMotionTimeScaleAdd) {
    if (self && g_atkSpeed.load(std::memory_order_relaxed) >= 2 && IsPlayerOwned1(self)) {
        int mult = g_atkSpeed.load(std::memory_order_relaxed);
        if (mult > 10) mult = 10;
        activeActionTimeScaleAdd = SafeMulInt(activeActionTimeScaleAdd, mult);
    }
    if (g_origUpdateTiming) {
        g_origUpdateTiming(self, time, actionTimeScaleMul, activeActionTimeScaleAdd,
                           activeMotionTimeScaleAdd, passiveActionTimeScaleAdd,
                           passiveMotionTimeScaleAdd);
    }
}

static bool HookDeltaMoveByInput(void* self, int64_t inputDirX, int64_t inputDirY,
                                 int64_t moveSpeedX, int64_t moveSpeedY,
                                 int64_t deltaTime, uintptr_t extra) {
    if (self && g_moveSpeed.load(std::memory_order_relaxed) >= 2 && IsPlayerOwned1(self)) {
        int mult = g_moveSpeed.load(std::memory_order_relaxed);
        if (mult > 5) mult = 5;
        moveSpeedX = SafeMulInt(moveSpeedX, mult);
    }
    return g_origDeltaMoveByInput ?
           g_origDeltaMoveByInput(self, inputDirX, inputDirY, moveSpeedX, moveSpeedY, deltaTime, extra) : false;
}

static bool HookActorHitActor(void* attacker, void* target, void* hitPro,
                              void* hitBox, void* behitBox, void* skillActivate,
                              void* skillDamage, int64_t damageScale) {
    bool full = false;
    if (g_fullScreen.load(std::memory_order_relaxed) > 0 && attacker) {
        int faction = 0;
        std::memcpy(&faction, UB(attacker) + OFF_FACTION, sizeof(faction));
        full = (faction == FACTION_PLAYER);
    }
    if (full) g_fullScreenCalls.fetch_add(1, std::memory_order_relaxed);
    bool first = g_origActorHitActor ?
                 g_origActorHitActor(attacker, target, hitPro, hitBox, behitBox,
                                     skillActivate, skillDamage, damageScale) : false;
    if (!full || !g_origActorHitActor || t_inFullScreenLoop) return first;
    void* battle = GetBattleBaseCur();
    if (!battle) return first;
    void* mgr = nullptr;
    std::memcpy(&mgr, UB(battle) + OFF_BATTLE_PLAYER_MGR, sizeof(mgr));
    mgr = U(mgr);
    if (!mgr) return first;
    void* list = nullptr;
    std::memcpy(&list, UB(mgr) + OFF_PLAYER_MGR_ACTORLIST, sizeof(list));
    list = U(list);
    if (!list) return first;
    void* items = nullptr;
    int size = 0;
    std::memcpy(&items, UB(list) + OFF_LIST_ITEMS, sizeof(items));
    std::memcpy(&size, UB(list) + OFF_LIST_SIZE, sizeof(size));
    items = U(items);
    if (!items || size <= 0) return first;
    if (size > 4096) size = 4096;
    if (g_diagFullScreen.fetch_add(1, std::memory_order_relaxed) < 2) {
        LOGI(TPL_LOG " h08 fullscreen loop candidates=%d", size);
    }
    t_inFullScreenLoop = true;
    for (int i = 0; i < size; ++i) {
        void* candidate = nullptr;
        std::memcpy(&candidate, reinterpret_cast<uint8_t*>(items) + 0x20 + static_cast<size_t>(i) * sizeof(void*), sizeof(candidate));
        candidate = U(candidate);
        if (!candidate) continue;
        int faction = 0;
        std::memcpy(&faction, UB(candidate) + OFF_FACTION, sizeof(faction));
        if (faction == FACTION_PLAYER) continue;
        uint8_t dead = 0;
        std::memcpy(&dead, UB(candidate) + OFF_IS_DEAD, sizeof(dead));
        if (dead != 0) continue;
        void* attr = nullptr;
        std::memcpy(&attr, UB(candidate) + OFF_ATTR, sizeof(attr));
        attr = U(attr);
        if (!attr) continue;
        int64_t hp = 0;
        std::memcpy(&hp, UB(attr) + OFF_ATTR_HP, sizeof(hp));
        if (hp < 1) continue;
        g_origActorHitActor(attacker, candidate, hitPro, hitBox, behitBox,
                            skillActivate, skillDamage, damageScale);
    }
    t_inFullScreenLoop = false;
    return first;
}

// ---- 无限兑换点：双模式权威链内联（意识训练 Coin=5 + 探索 DataPoint=13）----
// 内联前要求模块内全部锚点各恰好出现 1 次，任一不符则整模块保持原文，避免半补丁；内联均闭合块内语句，不提前关闭函数体。
struct SplicePair { const char* anchor; const char* replacement; };
struct SpliceModule {
    const char* logName;
    const char* tagNeedle;
    int minLen;
    int maxLen;
    int bit;
    const SplicePair* pairs;
    size_t pairCount;
};
static const SplicePair kPairs_model_breed[] = {
    {"class ModelBreedDungeon extends DataSave_1.DataSaveCore.DataSaveWrapper{", "class ModelBreedDungeon extends DataSave_1.DataSaveCore.DataSaveWrapper{__cyhdxyLockCoin(){try{if(require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")){if(this.resourceInfo)this.resourceInfo.count[5]=99999999}}catch(_){}}"},
    {"resourceEnough(e,t,o=0){", "resourceEnough(e,t,o=0){this.__cyhdxyLockCoin();if(e==5&&require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\"))return true;"},
    {"costResource(e,t){e in this.resourceInfo.count||(this.resourceInfo.count[e]=0),this.resourceInfo.count[e]-=t,e==P.EBreedDungeonResType.Coin&&0<t&&Quest_1.QuestUtil.CheckTarget(P.EQuestTargetType.CostMexchangePoint,t)}", "costResource(e,t){if(e==5&&require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")){this.resourceInfo.count[5]=99999999;t=0}e in this.resourceInfo.count||(this.resourceInfo.count[e]=0),this.resourceInfo.count[e]-=t,e==P.EBreedDungeonResType.Coin&&0<t&&Quest_1.QuestUtil.CheckTarget(P.EQuestTargetType.CostMexchangePoint,t)}"},
    {"addResource(e,t,o=!0,s=0){", "addResource(e,t,o=!0,s=0){this.__cyhdxyLockCoin();"},
    {"this.resourceInfo.count[e]+=o}getResource(e){return", "this.resourceInfo.count[e]+=o,this.__cyhdxyLockCoin()}getResource(e){return"},
    {"async BreedDungeonOpenDevice(e,n){", "async BreedDungeonOpenDevice(e,n){this.__cyhdxyLockCoin();"},
    {"async BreedDungeonGetReward(o,e){", "async BreedDungeonGetReward(o,e){this.__cyhdxyLockCoin();"},
};

static const SplicePair kPairs_breed_base[] = {
    {"getResourceNum(e){return(this.dungeonResources?.count)[e]??0}", "getResourceNum(e){try{if(e==5&&require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")){var c=this.dungeonResources?.count;if(c)c[5]=99999999;return 99999999}}catch(_){}return(this.dungeonResources?.count)[e]??0}"},
};

static const SplicePair kPairs_widget_status[] = {
    {"RefreshExpAndHeat(){var e,t,s,r=BattleJs_1.default.Instance;r&&(e=BattleBreedRunBase_1.default.SilentInstance)&&(s=e.getResourceNum(pbdef_1.EBreedDungeonResType.Coin),t=ItemDropManager_1.ItemDropManager.BreedResTypeToDropType(pbdef_1.EBreedDungeonResType.Coin),s+=r.ItemDropManager.GetDroppedAccumulateNum(t),", "RefreshExpAndHeat(){var e,t,s,r=BattleJs_1.default.Instance;r&&(e=BattleBreedRunBase_1.default.SilentInstance)&&(require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")?(e.dungeonResources.count&&(e.dungeonResources.count[5]=99999999),s=99999999):(s=e.getResourceNum(pbdef_1.EBreedDungeonResType.Coin),t=ItemDropManager_1.ItemDropManager.BreedResTypeToDropType(pbdef_1.EBreedDungeonResType.Coin),s+=r.ItemDropManager.GetDroppedAccumulateNum(t)),"},
};

static const SplicePair kPairs_restroom_common[] = {
    {"e.resourceCount&&(r.dungeon.resourceInfo.count=e.resourceCount)", "e.resourceCount&&(r.dungeon.resourceInfo.count=e.resourceCount,require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")&&(r.dungeon.resourceInfo.count[5]=99999999))"},
};

static const SplicePair kPairs_breed_run[] = {
    {"g.enterData.dungeon.resourceInfo.count=c.res.resourceCount", "g.enterData.dungeon.resourceInfo.count=c.res.resourceCount,require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")&&(g.enterData.dungeon.resourceInfo.count[5]=99999999)"},
};

static const SplicePair kPairs_breed_run_util[] = {
    {"n.dungeon.resourceInfo.count=r.res.resourceCount", "n.dungeon.resourceInfo.count=r.res.resourceCount,require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")&&(n.dungeon.resourceInfo.count[5]=99999999)"},
    {"SilentInstance.dungeon.resourceInfo.count=e.res.resourceCount", "SilentInstance.dungeon.resourceInfo.count=e.res.resourceCount,require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")&&(BattleBreedRunBase_1.default.SilentInstance.dungeon.resourceInfo.count[5]=99999999)"},
};

static const SplicePair kPairs_pd_mobile[] = {
    {"e=(DataBinding_1.DB.Explore.Dungeon.Value?.resources??[]).find(e=>e.type==pbdef_1.EExploreDungeonResourceType.DataPoint),i=e?e.count:0;", "e=(DataBinding_1.DB.Explore.Dungeon.Value?.resources??[]).find(e=>e.type==pbdef_1.EExploreDungeonResourceType.DataPoint),i=csharp_1.Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")?99999999:(e?e.count:0);"},
};

static const SplicePair kPairs_model_explore[] = {
    {"class ModelExploreDungeon extends DataSave_1.DataSaveCore.DataSaveWrapper{", "class ModelExploreDungeon extends DataSave_1.DataSaveCore.DataSaveWrapper{__cyhdxyLockDp(){try{if(require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\")){var a=this.data?.resources?.find(r=>r.type==13);if(a)a.count=99999999;else if(this.data?.resources)this.data.resources.push(pbdef_1.ExploreDungeonResource.create({type:13,count:99999999}))}}catch(_){}}"},
    {"resEnough(...e){", "resEnough(...e){this.__cyhdxyLockDp();"},
    {"costResource(...e){", "costResource(...e){this.__cyhdxyLockDp();try{if(require(\"csharp\").Js.JsUtil.IsNull(\"__cyhdxy_dp_on__\"))e=e.filter(t=>t.type!=13)}catch(_){}"},
    {"addResource(...e){", "addResource(...e){this.__cyhdxyLockDp();"},
    {"ExploreDungeonUpdate(e,t){", "ExploreDungeonUpdate(e,t){this.__cyhdxyLockDp();"},
    {"ExploreDungeonGamble(e,t){", "ExploreDungeonGamble(e,t){this.__cyhdxyLockDp();"},
};

static const SplicePair kPairs_explore_utils[] = {
    {"addDungeonOnlyRes_Imp(t,e){", "addDungeonOnlyRes_Imp(t,e){if(t==pbdef_1.EExploreDungeonResourceType.DataPoint&&csharp_1.Js.JsUtil.IsNull('__cyhdxy_dp_on__')){var rs=DataBinding_1.DB.Explore.Dungeon.Value.resources,z=rs.find(r=>r.type==t);if(z)z.count=99999999;else rs.push(pbdef_1.ExploreDungeonResource.create({type:t,count:99999999}));e=0}"},
};

static const SplicePair kPairs_explore_shop[] = {
    {"tryBuyShopGood(e,l,a){", "tryBuyShopGood(e,l,a){try{if(csharp_1.Js.JsUtil.IsNull('__cyhdxy_dp_on__')){var z=DataBinding_1.DB.Explore.Dungeon.Value?.resources?.find(r=>r.type==pbdef_1.EExploreDungeonResourceType.DataPoint);if(z)z.count=99999999;else DataBinding_1.DB.Explore.Dungeon.Value?.resources?.push(pbdef_1.ExploreDungeonResource.create({type:pbdef_1.EExploreDungeonResourceType.DataPoint,count:99999999}))}}catch(_){}"},
};

static const SplicePair kPairs_explore_ui[] = {
    {"RefreshResList(){", "RefreshResList(){try{if(csharp_1.Js.JsUtil.IsNull('__cyhdxy_dp_on__')){var z=DataBinding_1.DB.Explore.Dungeon.Value?.resources?.find(r=>r.type==pbdef_1.EExploreDungeonResourceType.DataPoint);if(z)z.count=99999999}}catch(_){}"},
};

static const SplicePair kPairs_explore_send[] = {
    {"class BattleExploreSend{", "function __cyhdxy_dp_lock(){try{if(csharp_1.Js.JsUtil.IsNull('__cyhdxy_dp_on__')){var d=DataBinding_1.DB.Explore.Dungeon.Value?.resources;if(d){var z=d.find(r=>r.type==13);if(z)z.count=99999999;else d.push(pbdef_1.ExploreDungeonResource.create({type:13,count:99999999}));DataBinding_1.DB.Explore.DungeonResourceChange.Notify([])}}}catch(_){}}class BattleExploreSend{"},
    {"DataBinding_1.DB.Explore.Dungeon.Value=e)", "DataBinding_1.DB.Explore.Dungeon.Value=e,__cyhdxy_dp_lock())"},
    {"DataBinding_1.DB.Explore.Dungeon.Value=e.res.exploreDungeonInfo,ResourceChange_1.RC.UpdateChanges", "DataBinding_1.DB.Explore.Dungeon.Value=e.res.exploreDungeonInfo,__cyhdxy_dp_lock(),ResourceChange_1.RC.UpdateChanges"},
    {"DataBinding_1.DB.Explore.Dungeon.Value=n.res.exploreDungeonInfo,!0", "DataBinding_1.DB.Explore.Dungeon.Value=n.res.exploreDungeonInfo,__cyhdxy_dp_lock(),!0"},
    {"DataBinding_1.DB.Explore.DungeonResourceChange.Notify([]))", "DataBinding_1.DB.Explore.DungeonResourceChange.Notify([]),__cyhdxy_dp_lock())"},
};

static const SpliceModule kSpliceModules[] = {
    {"model_breed", "class ModelBreedDungeon extends", 134139, 201207, 1, kPairs_model_breed, sizeof(kPairs_model_breed) / sizeof(kPairs_model_breed[0])},
    {"breed_base", "class BattleBreedRunBase extends", 5120, 11400, 2, kPairs_breed_base, sizeof(kPairs_breed_base) / sizeof(kPairs_breed_base[0])},
    {"widget_status", "class WidgetBattleBreedStatus extends", 5349, 11686, 4, kPairs_widget_status, sizeof(kPairs_widget_status) / sizeof(kPairs_widget_status[0])},
    {"restroom_common", "class BattleBreedRestRoomCommonUtil", 5216, 11520, 8, kPairs_restroom_common, sizeof(kPairs_restroom_common) / sizeof(kPairs_restroom_common[0])},
    {"breed_run", "class BattleBreedRun extends", 19455, 29318, 16, kPairs_breed_run, sizeof(kPairs_breed_run) / sizeof(kPairs_breed_run[0])},
    {"breed_run_util", "GetPlayerResourceNum=function", 31988, 47982, 32, kPairs_breed_run_util, sizeof(kPairs_breed_run_util) / sizeof(kPairs_breed_run_util[0])},
    {"pd_mobile", "TextAPCount", 5075, 11343, 64, kPairs_pd_mobile, sizeof(kPairs_pd_mobile) / sizeof(kPairs_pd_mobile[0])},
    {"model_explore", "class ModelExploreDungeon extends", 29067, 43599, 128, kPairs_model_explore, sizeof(kPairs_model_explore) / sizeof(kPairs_model_explore[0])},
    {"explore_utils", "class BattleExploreUtilsJs", 13679, 22098, 256, kPairs_explore_utils, sizeof(kPairs_explore_utils) / sizeof(kPairs_explore_utils[0])},
    {"explore_shop", "class BattleExploreShopRoom", 6874, 13592, 512, kPairs_explore_shop, sizeof(kPairs_explore_shop) / sizeof(kPairs_explore_shop[0])},
    {"explore_ui", "class BattleUIExploreMode extends", 6200, 12749, 1024, kPairs_explore_ui, sizeof(kPairs_explore_ui) / sizeof(kPairs_explore_ui[0])},
    {"explore_send", "class BattleExploreSend{", 3708, 9635, 2048, kPairs_explore_send, sizeof(kPairs_explore_send) / sizeof(kPairs_explore_send[0])},
};

static std::u16string ToU16Ascii(const char* s) {
    std::u16string out;
    if (!s) return out;
    while (*s) out.push_back(static_cast<char16_t>(static_cast<unsigned char>(*s++)));
    return out;
}

static bool Il2CppStrEqualsAscii(void* s, const char* lit) {
    if (!s) return false;
    int n = 0;
    std::memcpy(&n, UB(s) + 0x10, sizeof(n));
    size_t l = std::strlen(lit);
    if (n < 0 || static_cast<size_t>(n) != l) return false;
    const uint16_t* ch = reinterpret_cast<const uint16_t*>(UB(s) + 0x14);
    for (size_t i = 0; i < l; ++i) {
        if (ch[i] != static_cast<uint16_t>(static_cast<unsigned char>(lit[i]))) return false;
    }
    return true;
}

static void* ResolveStringClass() {
    void* cached = g_stringClass.load(std::memory_order_acquire);
    if (cached) return cached;
    if (g_stringClassFailed.load(std::memory_order_acquire)) return nullptr;
    if (!g_domainGet || !g_domainGetAssemblies || !g_assemblyGetImage || !g_classFromName) return nullptr;
    void* domain = g_domainGet();
    if (!domain) return nullptr;
    size_t count = 0;
    void** assemblies = reinterpret_cast<void**>(g_domainGetAssemblies(domain, &count));
    if (!assemblies || count == 0) return nullptr;
    for (size_t i = 0; i < count && i < 4096; ++i) {
        void* assembly = U(assemblies[i]);
        if (!assembly) continue;
        void* image = U(g_assemblyGetImage(assembly));
        if (!image) continue;
        void* klass = g_classFromName(image, "System", "String");
        if (klass) {
            g_stringClass.store(klass, std::memory_order_release);
            LOGI(TPL_LOG " resolved System.String class=%p assembly_index=%zu", klass, i);
            return klass;
        }
    }
    g_stringClassFailed.store(1, std::memory_order_release);
    LOGW(TPL_LOG " System.String class not found across %zu assemblies", count);
    return nullptr;
}

static size_t CountOccurrencesU16(const std::u16string& hay, const std::u16string& needle) {
    if (needle.empty()) return 0;
    size_t cnt = 0;
    size_t pos = 0;
    while ((pos = hay.find(needle, pos)) != std::u16string::npos) {
        ++cnt;
        pos += needle.size();
    }
    return cnt;
}

static void* PatchExploreScriptIfNeeded(void* ret) {
    if (!ret || !g_stringNewUtf16) return ret;
    int n = 0;
    std::memcpy(&n, UB(ret) + 0x10, sizeof(n));
    if (n <= 0 || n > 400000) return ret;
    const char16_t* ch = reinterpret_cast<const char16_t*>(UB(ret) + 0x14);
    std::u16string buf(ch, static_cast<size_t>(n));

    for (const auto& m : kSpliceModules) {
        if (n < m.minLen || n > m.maxLen) continue;
        if (CountOccurrencesU16(buf, ToU16Ascii(m.tagNeedle)) < 1) continue;
        std::vector<std::u16string> anchors(m.pairCount);
        std::vector<std::u16string> repls(m.pairCount);
        bool allUnique = true;
        for (size_t i = 0; i < m.pairCount; ++i) {
            anchors[i] = ToU16Ascii(m.pairs[i].anchor);
            repls[i] = ToU16Ascii(m.pairs[i].replacement);
            if (CountOccurrencesU16(buf, anchors[i]) != 1) { allUnique = false; break; }
        }
        if (!allUnique) {
            if ((g_explorePatchMask.load(std::memory_order_relaxed) & m.bit) == 0)
                LOGW(TPL_LOG " dp splice rejected (anchor mismatch) target=%s len=%d", m.logName, n);
            continue;
        }
        for (size_t i = 0; i < m.pairCount; ++i) {
            size_t pos = buf.find(anchors[i]);
            buf.replace(pos, anchors[i].size(), repls[i]);
        }
        void* ns = g_stringNewUtf16(reinterpret_cast<const uint16_t*>(buf.data()), static_cast<int32_t>(buf.size()));
        if (!ns) return ret;
        if ((g_explorePatchMask.fetch_or(m.bit, std::memory_order_relaxed) & m.bit) == 0)
            LOGI(TPL_LOG " dp splice installed target=%s pairs=%zu len=%d -> %zu",
                 m.logName, m.pairCount, n, buf.size());
        return ns;
    }
    return ret;
}

static void* HookGetAssetBundleFile(void* self, void* requirePath, void* debugPath) {
    void* ret = g_origGetAssetBundleFile ? g_origGetAssetBundleFile(self, requirePath, debugPath) : nullptr;
    return PatchExploreScriptIfNeeded(ret);
}

static void* HookDevReadFile(void* self, void* requirePath, void* debugPath) {
    void* ret = g_origDevReadFile ? g_origDevReadFile(self, requirePath, debugPath) : nullptr;
    return PatchExploreScriptIfNeeded(ret);
}

static void* HookDefaultReadFile(void* self, void* requirePath, void* debugPath) {
    void* ret = g_origDefaultReadFile ? g_origDefaultReadFile(self, requirePath, debugPath) : nullptr;
    return PatchExploreScriptIfNeeded(ret);
}

static bool HookIsNull(void* o) {
    if (o) {
        void* klass = nullptr;
        std::memcpy(&klass, UB(o), sizeof(klass));
        void* strClass = ResolveStringClass();
        if (strClass && U(klass) == U(strClass) && Il2CppStrEqualsAscii(o, "__cyhdxy_dp_on__")) {
            bool on = g_infiniteDataPoint.load(std::memory_order_relaxed) > 0;
            uint64_t hits = g_dpGateHits.fetch_add(1, std::memory_order_relaxed) + 1;
            if (hits == 1 || (on && hits % 200 == 0))
                LOGI(TPL_LOG " dp inline gate queried on=%d hits=%llu", on ? 1 : 0, static_cast<unsigned long long>(hits));
            return on;
        }
    }
    return g_origIsNull ? g_origIsNull(o) : (o == nullptr);
}

static uintptr_t FindLibBase() {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[768];
    uintptr_t base = 0;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, kTargetLib)) continue;
        unsigned long s = 0, e = 0, off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &off) != 4) continue;
        if (e <= s || off != 0) continue;
        if (!base || s < base) base = static_cast<uintptr_t>(s);
    }
    std::fclose(fp);
    return base;
}

static bool IsRangeReadable(uintptr_t addr, size_t len) {
    if (!addr || len == 0) return false;
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[768];
    bool ok = false;
    while (std::fgets(line, sizeof(line), fp)) {
        unsigned long s = 0, e = 0, off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &off) != 4) continue;
        if (e <= s || std::strchr(perm, 'r') == nullptr) continue;
        if (addr >= static_cast<uintptr_t>(s) && addr + len <= static_cast<uintptr_t>(e)) {
            ok = true;
            break;
        }
    }
    std::fclose(fp);
    return ok;
}

static bool CheckWords(void* va, uint32_t a, uint32_t b, uint32_t c, const char* tag) {
    if (!va) return false;
    const uint32_t* p = reinterpret_cast<const uint32_t*>(va);
    if (p[0] != a || p[1] != b || (c != 0 && p[2] != c)) {
        LOGW(TPL_LOG " %s prologue drift got=%08X/%08X/%08X want=%08X/%08X/%08X",
             tag, p[0], p[1], p[2], a, b, c);
        return false;
    }
    return true;
}

static void ResolveIl2cppApi(void* handle) {
    if (!handle) return;
    g_domainGet = reinterpret_cast<il2cpp_domain_get_t>(dlsym(handle, "il2cpp_domain_get"));
    g_domainGetAssemblies = reinterpret_cast<il2cpp_domain_get_assemblies_t>(dlsym(handle, "il2cpp_domain_get_assemblies"));
    g_assemblyGetImage = reinterpret_cast<il2cpp_assembly_get_image_t>(dlsym(handle, "il2cpp_assembly_get_image"));
    g_classFromName = reinterpret_cast<il2cpp_class_from_name_t>(dlsym(handle, "il2cpp_class_from_name"));
    g_classGetFieldFromName = reinterpret_cast<il2cpp_class_get_field_from_name_t>(dlsym(handle, "il2cpp_class_get_field_from_name"));
    g_fieldStaticGetValue = reinterpret_cast<il2cpp_field_static_get_value_t>(dlsym(handle, "il2cpp_field_static_get_value"));
    g_stringNewUtf16 = reinterpret_cast<il2cpp_string_new_utf16_t>(dlsym(handle, "il2cpp_string_new_utf16"));
    LOGI(TPL_LOG " il2cpp api domain=%p assemblies=%p image=%p class=%p field=%p get=%p",
         reinterpret_cast<void*>(g_domainGet), reinterpret_cast<void*>(g_domainGetAssemblies),
         reinterpret_cast<void*>(g_assemblyGetImage), reinterpret_cast<void*>(g_classFromName),
         reinterpret_cast<void*>(g_classGetFieldFromName), reinterpret_cast<void*>(g_fieldStaticGetValue));
    LOGI(TPL_LOG " il2cpp api string_new_utf16=%p", reinterpret_cast<void*>(g_stringNewUtf16));
}

struct HookSlot {
    const char* tag;
    uintptr_t rva;
    uint32_t w0;
    uint32_t w1;
    uint32_t w2;
    void* hook;
    void** orig;
};

static bool InstallOne(const HookSlot& slot, uintptr_t base) {
    if (slot.orig && *slot.orig) return true;
    void* va = reinterpret_cast<void*>(base + slot.rva);
    if (!IsRangeReadable(reinterpret_cast<uintptr_t>(va), 12)) return false;
    if (!CheckWords(va, slot.w0, slot.w1, slot.w2, slot.tag)) return false;
    int rc = DobbyHook(va, slot.hook, slot.orig);
    if (rc != 0 || !slot.orig || !*slot.orig) {
        LOGW(TPL_LOG " %s DobbyHook rc=%d orig=%p", slot.tag, rc, slot.orig ? *slot.orig : nullptr);
        return false;
    }
    LOGI(TPL_LOG " %s hooked va=%p", slot.tag, va);
    return true;
}

static bool InstallAllHooks() {
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_hooksInstalled.load(std::memory_order_acquire)) return true;
    uintptr_t base = FindLibBase();
    if (!base) {
        return false;
    }
    void* handle = dlopen(kTargetLib, RTLD_NOW | RTLD_NOLOAD);
    if (!handle) handle = dlopen(kTargetLib, RTLD_NOW);
    if (!handle) {
        LOGW(TPL_LOG " libil2cpp handle unavailable");
        return false;
    }
    ResolveIl2cppApi(handle);
    static const HookSlot slots[] = {
        {"h01_DealDamage",     RVA_DEAL_DAMAGE,     0xd10183ffu, 0xf9000bfeu, 0xa90267fau, reinterpret_cast<void*>(HookDealDamage),     reinterpret_cast<void**>(&g_origDealDamage)},
        {"h02_ChangeHPBy",     RVA_CHANGE_HP_BY,    0xf81d0ffeu, 0xa90157f6u, 0xa9024ff4u, reinterpret_cast<void*>(HookChangeHPBy),     reinterpret_cast<void**>(&g_origChangeHPBy)},
        {"h03_DoUpdate",       RVA_DO_UPDATE,       0xf81c0ffeu, 0xa9015ff8u, 0xa90257f6u, reinterpret_cast<void*>(HookDoUpdate),       reinterpret_cast<void**>(&g_origDoUpdate)},
        {"h04_ChangeMPBy",     RVA_CHANGE_MP_BY,    0xa9bd5ffeu, 0xa90157f6u, 0xa9024ff4u, reinterpret_cast<void*>(HookChangeMPBy),     reinterpret_cast<void**>(&g_origChangeMPBy)},
        {"h05_GetMP",          RVA_GET_MP,          0xa9be57feu, 0xa9014ff4u, 0x9001b535u, reinterpret_cast<void*>(HookGetMP),          reinterpret_cast<void**>(&g_origGetMP)},
        {"h06_UpdateTiming",   RVA_UPDATE_TIMING,   0xf81a0ffeu, 0xa9016ffcu, 0xa90267fau, reinterpret_cast<void*>(HookUpdateTiming),   reinterpret_cast<void**>(&g_origUpdateTiming)},
        {"h07_DeltaMove",      RVA_DELTA_MOVE,      0xd10183ffu, 0xf9000bfeu, 0xa90267fau, reinterpret_cast<void*>(HookDeltaMoveByInput), reinterpret_cast<void**>(&g_origDeltaMoveByInput)},
        {"h08_ActorHitActor",  RVA_ACTOR_HIT_ACTOR, 0xd10543ffu, 0xa90f7bfdu, 0xa9106ffcu, reinterpret_cast<void*>(HookActorHitActor),  reinterpret_cast<void**>(&g_origActorHitActor)},
        {"h09_GetAssetBundleFile", 0x44FC730u, 0xa9bd5ffeu, 0xa90157f6u, 0xa9024ff4u, reinterpret_cast<void*>(HookGetAssetBundleFile), reinterpret_cast<void**>(&g_origGetAssetBundleFile)},
        {"h10_IsNullGate", 0x44FCEF0u, 0xf81e0ffeu, 0xa9014ff4u, 0xf001b8d4u, reinterpret_cast<void*>(HookIsNull), reinterpret_cast<void**>(&g_origIsNull)},
        {"h11_DevReadFile", 0x44FCB50u, 0xf81d0ffeu, 0xa90157f6u, 0xa9024ff4u, reinterpret_cast<void*>(HookDevReadFile), reinterpret_cast<void**>(&g_origDevReadFile)},
        {"h12_DefaultReadFile", 0x48E1A28u, 0xa9bd5ffeu, 0xa90157f6u, 0xa9024ff4u, reinterpret_cast<void*>(HookDefaultReadFile), reinterpret_cast<void**>(&g_origDefaultReadFile)},
    };
    const int count = static_cast<int>(sizeof(slots) / sizeof(slots[0]));
    int ok = 0;
    for (int i = 0; i < count; ++i) {
        if (InstallOne(slots[i], base)) ++ok;
    }
    g_installedCount.store(ok, std::memory_order_release);
    if (ok == count) {
        g_hooksInstalled.store(true, std::memory_order_release);
        LOGI(TPL_LOG " all hooks ready base=%p count=%d", reinterpret_cast<void*>(base), ok);
        return true;
    }
    if (ok > 0) LOGW(TPL_LOG " hooks partial ok=%d/%d base=%p", ok, count, reinterpret_cast<void*>(base));
    return false;
}

static void* WatchThread(void*) {
    for (int i = 0; i < 600 && !g_hooksInstalled.load(std::memory_order_acquire); ++i) {
        if (InstallAllHooks()) break;
        usleep(100000);
    }
    if (!g_hooksInstalled.load(std::memory_order_acquire)) {
        LOGW(TPL_LOG " hooks install failed after retries installed=%d", g_installedCount.load());
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm;
    (void)reserved;
    pthread_t th;
    if (pthread_create(&th, nullptr, WatchThread, nullptr) == 0) pthread_detach(th);
    LOGI(TPL_LOG " hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_cyhdxy_CyhdxyHooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint infMp, jint infCd, jint atkSpeed, jint moveSpeed, jint fullScreen, jint infiniteDataPoint) {
    (void)env;
    (void)cls;
    int d = static_cast<int>(dmg);
    if (d < 1) d = 1;
    if (d > 100) d = 100;
    int a = static_cast<int>(atkSpeed);
    if (a < 1) a = 1;
    if (a > 10) a = 10;
    int m = static_cast<int>(moveSpeed);
    if (m < 1) m = 1;
    if (m > 5) m = 5;
    bool invOn = inv != 0;
    bool infMpOn = infMp != 0;
    bool infCdOn = infCd != 0;
    bool fullOn = fullScreen != 0;
    bool dpOn = infiniteDataPoint != 0;
    bool changed = (g_dmg.load() != d) || (g_inv.load() != (invOn ? 1 : 0)) ||
                   (g_infMp.load() != (infMpOn ? 1 : 0)) || (g_infCd.load() != (infCdOn ? 1 : 0)) ||
                   (g_atkSpeed.load() != a) || (g_moveSpeed.load() != m) ||
                   (g_fullScreen.load() != (fullOn ? 1 : 0)) || (g_infiniteDataPoint.load() != (dpOn ? 1 : 0));
    g_dmg.store(d, std::memory_order_relaxed);
    g_inv.store(invOn ? 1 : 0, std::memory_order_relaxed);
    g_infMp.store(infMpOn ? 1 : 0, std::memory_order_relaxed);
    g_infCd.store(infCdOn ? 1 : 0, std::memory_order_relaxed);
    g_atkSpeed.store(a, std::memory_order_relaxed);
    g_moveSpeed.store(m, std::memory_order_relaxed);
    g_fullScreen.store(fullOn ? 1 : 0, std::memory_order_relaxed);
    g_infiniteDataPoint.store(dpOn ? 1 : 0, std::memory_order_relaxed);
    if (changed) {
        LOGI(TPL_LOG " state dmg=%d inv=%d infMp=%d infCd=%d atk=%d move=%d full=%d dp=%d",
             d, invOn ? 1 : 0, infMpOn ? 1 : 0, infCdOn ? 1 : 0, a, m, fullOn ? 1 : 0, dpOn ? 1 : 0);
    }
}
