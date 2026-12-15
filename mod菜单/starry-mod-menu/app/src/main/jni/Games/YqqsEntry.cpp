/* ================================================================
 *  YqqsEntry — 元气骑士 (com.ChillyRoom.DungeonShooter) 8.8.1 TapTap 星光版
 *
 *  game_id: 元气骑士（全名）→ yqqs（拼音首字母，与后台 games.game_id 同步）
 *  featureList 下标 = featNum；0 为 Category_战斗 占位，与 YqqsMod.h enum 对齐。
 * ================================================================ */
#include "ModEntry.h"
#include "YqqsMod.h"

static const char* kYqqs_Features[] = {
    "Category_战斗",              // 0  占位
    "Toggle_无限资源",            // 1  YQQS_FEAT_RES
    "Slider_伤害倍率:1:100:1",    // 2  YQQS_FEAT_DMG
    "Toggle_无敌",                // 3  YQQS_FEAT_INV
    "Toggle_无限技能",            // 4  YQQS_FEAT_SKILL
    "Slider_移速倍率:1:3:1",      // 5  YQQS_FEAT_MSPEED
    "Slider_射速倍率:1:10:1",     // 6  YQQS_FEAT_FSPEED
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Yqqs",
        .authGameId = "yqqs",
        .featureList = kYqqs_Features,
        .featureCount = (int)(sizeof(kYqqs_Features) / sizeof(kYqqs_Features[0])),

        .waitLib = "libil2cpp.so",
        .initDelayMs = 3000000,
        .initRetryMax = 180,
        .initRetryIntervalMs = 2000000,
        .tickIntervalMs = 200000,

        .onLoad = nullptr,
        .tryInit = Yqqs_TryInit,
        .isReady = Yqqs_IsReady,
        .tick = Yqqs_Tick,
        .onFeatureChanged = Yqqs_OnFeatureChanged,
        .onValueChanged = Yqqs_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Yqqs_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
