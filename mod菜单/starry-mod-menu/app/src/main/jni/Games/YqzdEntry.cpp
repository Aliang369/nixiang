/* ================================================================
 *  YqzdEntry — 遗弃之地 (com.hortor.yqzd) 注册表入口
 *
 *  ★ 不可改的菜单项增删只能改本文件；MainModern.cpp / Main.cpp 零接触。
 * ================================================================ */
#include "ModEntry.h"
#include "YqzdMod.h"

static const char* kYqzd_Features[] = {
    "Category_战斗",          // 0  YQZD_FEAT_CAT_BATTLE
    "Toggle_无敌",            // 1  YQZD_FEAT_INV
    "Slider_伤害倍率:1:100",  // 2  YQZD_FEAT_DMG（默认 1 = 原伤害）
    "Toggle_免广告",          // 3  YQZD_FEAT_ADFREE
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Yqzd",
        .authGameId = "yqzd",
        .featureList = kYqzd_Features,
        .featureCount = (int)(sizeof(kYqzd_Features) / sizeof(kYqzd_Features[0])),

        .waitLib = "libcocos.so",
        .initDelayMs = 3000000,
        .initRetryMax = 400,
        .initRetryIntervalMs = 500000,
        .tickIntervalMs = 200000,

        .onLoad = nullptr,
        .tryInit = Yqzd_TryInit,
        .isReady = Yqzd_IsReady,
        .tick = Yqzd_Tick,
        .onFeatureChanged = Yqzd_OnFeatureChanged,
        .onValueChanged = Yqzd_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Yqzd_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
