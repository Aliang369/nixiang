/* ================================================================
 *  黑子的篮球：街头对决 — 注册表入口（MainModern.cpp 经 GameMod_Get 读取）
 *  game_id = hzdlq（全名拼音首字母：黑h 子z 的d 篮l 球q 街头对决）
 *
 *  铁律：改菜单/初始化节奏/回调只改本文件；MainModern.cpp / Main.cpp /
 *        GameConfig.h / 公共 Android.mk 永不需要动。
 *  featureList 下标 = featNum（Category_ 占下标），与 Mod 的 enum 对齐。
 * ================================================================
 */
#include "ModEntry.h"
#include "HzdlqMod.h"

static const char* kHzdlq_Features[] = {
    "Category_技能",                    // 0 分组占位
    "Toggle_无限技能无冷却",            // 1 HZDLQ_FEAT_NOCD（框架只识别 Toggle_/CheckBox_ 开关）
    "Toggle_投篮命中必进",              // 2 HZDLQ_FEAT_GOAL（与本组同行追加，不新开 Category）
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "hzdlq",
        .authGameId = "hzdlq",          // 官方中文全名拼音首字母（本游戏新增，未与存量冲突）
        .featureList = kHzdlq_Features,
        .featureCount = (int)(sizeof(kHzdlq_Features) / sizeof(kHzdlq_Features[0])),

        .waitLib = "libil2cpp.so",       // Unity IL2CPP
        .initDelayMs = 3000000,          // 微秒=3s：避开 il2cpp 半初始化窗口
        .initRetryMax = 120,
        .initRetryIntervalMs = 500000,   // 微秒=500ms 重试间隔
        .tickIntervalMs = 200000,        // 微秒=200ms 主循环节流

        .onLoad = nullptr,
        .tryInit = Hzdlq_TryInit,
        .isReady = Hzdlq_IsReady,
        .tick = Hzdlq_Tick,
        .onFeatureChanged = Hzdlq_OnFeatureChanged,
        .onValueChanged = Hzdlq_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Hzdlq_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
