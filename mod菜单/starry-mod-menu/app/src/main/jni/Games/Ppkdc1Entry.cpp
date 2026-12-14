/* ================================================================
 *  跑跑卡丁车 1.48.2 · 定制版（ppkdc1）— 注册表入口
 *
 *  独立 game_id：ppkdc1（原版 ppkdc 不动）。
 *  菜单 = 原版 3 项 + 速度倍率滑块，把「提前跑」换成「无限防御」。
 * ================================================================ */
#include "ModEntry.h"
#include "Ppkdc1Mod.h"

static const char* kPpkdc1_Features[] = {
    "Category_竞速",          // 0
    "Slider_速度倍率:1:5",    // 1  PPKDC1_FEAT_SPD      1→1.1x … 5→1.5x
    "Toggle_集气速度",        // 2  PPKDC1_FEAT_CHARGE
    "Toggle_无限防御",        // 3  PPKDC1_FEAT_DEFENSE（替代原版「提前跑」）
    "Toggle_加速",            // 4  PPKDC1_FEAT_ACCEL
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Ppkdc1",
        .authGameId = "ppkdc1",         // 定制版独立号：原版 ppkdc 后加 1
        .featureList = kPpkdc1_Features,
        .featureCount = (int)(sizeof(kPpkdc1_Features) / sizeof(kPpkdc1_Features[0])),

        .waitLib = "libil2cpp.so",
        .initDelayMs = 10000000,        // 10s（微秒）：等 il2cpp 完成初始化后再碰 Il2Cpp API / 装钩
        .initRetryMax = 120,
        .initRetryIntervalMs = 2000000,
        .tickIntervalMs = 200000,

        .onLoad = nullptr,
        .tryInit = Ppkdc1_TryInit,
        .isReady = Ppkdc1_IsReady,
        .tick = Ppkdc1_Tick,
        .onFeatureChanged = Ppkdc1_OnFeatureChanged,
        .onValueChanged = Ppkdc1_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Ppkdc1_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
