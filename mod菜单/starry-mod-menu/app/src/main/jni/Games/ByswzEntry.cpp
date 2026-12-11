/* ================================================================
 *  ByswzEntry — 冰原守卫者 1.5.2 TapTap 注册表入口
 *
 *  game_id 推导：全名「冰原守卫者」→ 冰(b) 原(y) 守(s) 卫(w) 者(z) → byswz
 *  目标库：libtolua.so（tolua / LuaJIT 2.1；libil2cpp.so 的 metadata 加密，
 *          静态 IL2CPP 路线不作为本任务依据）。
 *
 *  菜单下标与 ByswzMod.h 的 enum 严格对齐：
 *    0 Category_战斗（占位）
 *    1 Toggle_无敌
 *    2 Toggle_秒杀
 *    3 Slider_移动速度:1:5:1
 * ================================================================ */
#include "ModEntry.h"
#include "ByswzMod.h"

static const char* kByswz_Features[] = {
    "Category_战斗",              // 0
    "Toggle_无敌",                // 1  BYSWZ_FEAT_INV
    "Toggle_秒杀",                // 2  BYSWZ_FEAT_KILL
    "Slider_移动速度:1:5:1",       // 3  BYSWZ_FEAT_SPD
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Byswz",
        .authGameId = "byswz",
        .featureList = kByswz_Features,
        .featureCount = (int)(sizeof(kByswz_Features) / sizeof(kByswz_Features[0])),

        .waitLib = "libtolua.so",
        .initDelayMs = 1500000,          // 微秒：等库命中后 1.5s
        .initRetryMax = 120,             // 120 × 1s ≈ 2min 预算
        .initRetryIntervalMs = 1000000,  // 微秒
        .tickIntervalMs = 200000,        // 微秒：200ms

        .onLoad = nullptr,
        .tryInit = Byswz_TryInit,
        .isReady = Byswz_IsReady,
        .tick = Byswz_Tick,
        .onFeatureChanged = Byswz_OnFeatureChanged,
        .onValueChanged = Byswz_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Byswz_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
