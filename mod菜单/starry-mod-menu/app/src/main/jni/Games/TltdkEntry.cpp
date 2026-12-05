/* 贪婪洞窟 6.1.1 TapTap：modern 注册表入口。 */
#include "ModEntry.h"
#include "Includes/SecStrings.hpp"
#include "TltdkMod.h"

static const char* kTltdk_Features[] = {
    "Slider_伤害倍率:1:1000:1", // 0  TLTDK_FEAT_DMG_MUL
    "Toggle_无敌",              // 1  TLTDK_FEAT_INV
    "Toggle_金砖获取百倍",      // 2  TLTDK_FEAT_GOLD_X100
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Tltdk",
        .authGameId = "tldk",
        .featureList = kTltdk_Features,
        .featureCount = (int)(sizeof(kTltdk_Features) / sizeof(kTltdk_Features[0])),

        .waitLib = sec_lib_cocos2dcpp(),
        .initDelayMs = 0,
        .initRetryMax = 20,
        .initRetryIntervalMs = 100000,
        .tickIntervalMs = 500000,

        .onLoad = nullptr,
        .tryInit = Tltdk_TryInit,
        .isReady = Tltdk_IsReady,
        .tick = Tltdk_Tick,
        .onFeatureChanged = Tltdk_OnFeatureChanged,
        .onValueChanged = Tltdk_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Tltdk_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
