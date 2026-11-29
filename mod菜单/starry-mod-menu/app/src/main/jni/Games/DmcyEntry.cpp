/* ================================================================
 *  DmcyEntry.cpp — 盗墓长生印 3.3.8 注册表入口
 *  菜单下标 = featNum：0 Category / 1 金钱 / 2 钻石 / 3 道具数量 / 4 全道具添加
 * ================================================================ */
#include "ModEntry.h"
#include "DmcyMod.h"

static const char* kDmcy_Features[] = {
    "Category_修改",     // 0  分组
    "Toggle_金钱无限",   // 1  DMCY_FEAT_MONEY
    "Toggle_钻石无限",   // 2  DMCY_FEAT_ZUAN
    "Toggle_道具添加",   // 3  DMCY_FEAT_GM（打开后显示 GM 道具面板）
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "DM",
        .authGameId = "dmcsy",
        .featureList = kDmcy_Features,
        .featureCount = (int)(sizeof(kDmcy_Features) / sizeof(kDmcy_Features[0])),

        .waitLib = "libcocos2dcpp.so",
        .initDelayMs = 0,             // 微秒
        .initRetryMax = 120,          // 启动期重试 120 次
        .initRetryIntervalMs = 1000000, // 1s（微秒）
        .tickIntervalMs = 200000,     // 200ms（微秒）

        .onLoad = nullptr,
        .tryInit = Dmcy_TryInit,
        .isReady = Dmcy_IsReady,
        .tick = Dmcy_Tick,
        .onFeatureChanged = Dmcy_OnFeatureChanged,
        .onValueChanged = Dmcy_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Dmcy_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
