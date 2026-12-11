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
#include "EzlxMod.h"

static const char* kEzlx_Features[] = {
    "Category_战斗",              // 0
    "Slider_伤害倍率:1:100:1",    // 1  EZLX_FEAT_DMG（1 = 关闭）
    "Slider_移速倍率:1:5:1",      // 2  EZLX_FEAT_SPD（1 = 关闭）
    "Toggle_无敌",                // 3  EZLX_FEAT_INV
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Ezlx",
        .authGameId = "ezlx",          // 二重螺旋 -> ezlx（官方中文全名首字母）
        .featureList = kEzlx_Features,
        .featureCount = (int)(sizeof(kEzlx_Features) / sizeof(kEzlx_Features[0])),

        .waitLib = "libUE4.so",         // UE4 引擎库（包内 440,600,408 B，未剥离）
        .initDelayMs = 0,               // 库映射即可挂钩，无需额外延迟
        .initRetryMax = 120,            // 启动期重试上限；死锁案（如 gjc2）改 0 = Tick 懒加载
        .initRetryIntervalMs = 500000,
        .tickIntervalMs = 200000,

        .onLoad = nullptr,              // TODO: EarlyHook / 过检补丁 / 菜单 bootstrap 在此挂
        .tryInit = Ezlx_TryInit,
        .isReady = Ezlx_IsReady,
        .tick = Ezlx_Tick,
        .onFeatureChanged = Ezlx_OnFeatureChanged,
        .onValueChanged = Ezlx_OnValueChanged,
        .onInputChanged = nullptr,      // 有 InputText/InputValue 才接
        .forceClear = Ezlx_ForceClear,
        .onApplyPlayPatch = nullptr,    // 有 OTA 偏移热更才接
    };
    return &mod;
}
