/* ================================================================
 *  LtzjEntry.cpp — 雷霆战机 1.30.5 注册表入口
 *
 *  菜单（下标 = featNum，与 LtzjMod.h 的 LtzjFeat 对齐）：
 *    0 Category_战斗
 *    1 Slider_伤害倍率 1..100  LTZJ_FEAT_DMG100
 *    2 Toggle_无敌          LTZJ_FEAT_INVINCIBLE
 *    3 Toggle_免广告        LTZJ_FEAT_NO_AD
 *    4 Slider_战斗速度 1..10（1=原速）  LTZJ_FEAT_SPEED
 *
 *  实现形态：零 native hook；经 evalString 注入 JS，运行时改类原型（System.entries 取类）。
 *  改菜单/节奏/回调只改本文件；MainModern/Main/GameConfig/公共 mk 不动。
 * ================================================================ */
#include "ModEntry.h"
#include "LtzjMod.h"

static const char* kLtzj_Features[] = {
    "Category_战斗",              // 0
    "Slider_伤害倍率:1:100:1",      // 1（1..100，默认 1）
    "Toggle_无敌",                // 2
    "Toggle_免广告",              // 3
    "Slider_战斗速度:1:10:1",     // 4（1..10，默认 1 = 原速）
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Ltzj",
        .authGameId = "ltzj",
        .featureList = kLtzj_Features,
        .featureCount = (int)(sizeof(kLtzj_Features) / sizeof(kLtzj_Features[0])),

        .waitLib = "libcocos.so",
        .initDelayMs = 0,
        .initRetryMax = 300,
        .initRetryIntervalMs = 200000,   // 200ms
        .tickIntervalMs = 200000,        // 200ms

        .onLoad = Ltzj_OnLoad,
        .tryInit = Ltzj_TryInit,
        .isReady = Ltzj_IsReady,
        .tick = Ltzj_Tick,
        .onFeatureChanged = Ltzj_OnFeatureChanged,
        .onValueChanged = Ltzj_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Ltzj_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
