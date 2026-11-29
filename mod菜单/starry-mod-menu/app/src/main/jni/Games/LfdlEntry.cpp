/* ================================================================
 *  LfdlEntry.cpp — 流放地牢 1.0 注册表入口
 *  菜单下标 = featNum：0 Category / 1 无敌 / 2 伤害倍率 / 3 战斗加速
 * ================================================================ */
#include "ModEntry.h"
#include "LfdlMod.h"

static const char* kLfdl_Features[] = {
    "Category_战斗",                 // 0
    "Toggle_无敌",                   // 1  LFDL_FEAT_INV
    "Slider_伤害倍率:1:100:1",       // 2  LFDL_FEAT_DMG
    "Slider_战斗速度:1:5:1",         // 3  LFDL_FEAT_SPD
    "Toggle_免广告",                 // 4  LFDL_FEAT_NOAD
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Lfdl",
        .authGameId = "lfdl",
        .featureList = kLfdl_Features,
        .featureCount = (int)(sizeof(kLfdl_Features) / sizeof(kLfdl_Features[0])),

        .waitLib = "libcocos.so",
        .initDelayMs = 0,
        .initRetryMax = 300,
        .initRetryIntervalMs = 200000,
        .tickIntervalMs = 200000,

        .onLoad = Lfdl_OnLoad,
        .tryInit = Lfdl_TryInit,
        .isReady = Lfdl_IsReady,
        .tick = Lfdl_Tick,
        .onFeatureChanged = Lfdl_OnFeatureChanged,
        .onValueChanged = Lfdl_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Lfdl_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
