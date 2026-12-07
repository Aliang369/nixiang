/* ================================================================
 *  {Game}Entry — 注册表入口模板（MainModern.cpp 经 GameMod_Get 读取）
 *
 *  生成：new_game_mod.sh 自动复制为 {Game}Entry.cpp 并替换标识。
 *  职责：只填一张 StarryGameMod 表（菜单 / 初始化参数 / 回调接线）。
 *
 *  铁律：
 *    - 改菜单、调初始化节奏、增删回调 → 只改本文件
 *    - MainModern.cpp / Main.cpp / GameConfig.h / 公共 Android.mk 永不需要动
 *    - 不用的回调留 nullptr，不要造假实现
 *    - featureList 下标 = featNum（Category_ 占下标），与 Mod 的 enum 对齐
 * ================================================================
 */
#include "ModEntry.h"
#include "DudlMod.h"

static const char* kDudl_Features[] = {
    "Category_战斗",            // 0
    "Toggle_无敌",              // 1  DUDL_FEAT_INV
    "Slider_伤害倍率:1:100:1",  // 2  DUDL_FEAT_DMG（默认 1 = 不放大）
    "Slider_战斗加速:1:3:1",    // 3  DUDL_FEAT_SPD（默认 1 = 原速）
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Dudl",
        .authGameId = "ddlezj",         // 嘟嘟脸恶作剧（官方中文名拼音首字母）
        .featureList = kDudl_Features,
        .featureCount = (int)(sizeof(kDudl_Features) / sizeof(kDudl_Features[0])),

        .waitLib = "libil2cpp.so",
        .initDelayMs = 200000,          // 200 ms（单位=微秒）
        .initRetryMax = 120,            // 120 × 200 ms = 24 s 启动预算
        .initRetryIntervalMs = 200000,  // 200 ms
        .tickIntervalMs = 200000,       // 200 ms

        .onLoad = nullptr,              // TODO: EarlyHook / 过检补丁 / 菜单 bootstrap 在此挂
        .tryInit = Dudl_TryInit,
        .isReady = Dudl_IsReady,
        .tick = Dudl_Tick,
        .onFeatureChanged = Dudl_OnFeatureChanged,
        .onValueChanged = Dudl_OnValueChanged,
        .onInputChanged = nullptr,      // 有 InputText/InputValue 才接
        .forceClear = Dudl_ForceClear,
        .onApplyPlayPatch = nullptr,    // 有 OTA 偏移热更才接
    };
    return &mod;
}
