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
#include "LsxytlyMod.h"

static const char* kLsxytly_Features[] = {
    "Category_战斗",        // 0（占位分组）
    "Toggle_无敌",          // 1  LSXYTLY_FEAT_INV
    "Toggle_秒杀",          // 2  LSXYTLY_FEAT_KILL
    "Toggle_全屏秒杀",      // 3  LSXYTLY_FEAT_KILLALL
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Lsxytly",
        .authGameId = "lsxytly",   // TODO: 后台 games.game_id（官方中文名拼音首字母，勿与存量冲突）
        .featureList = kLsxytly_Features,
        .featureCount = (int)(sizeof(kLsxytly_Features) / sizeof(kLsxytly_Features[0])),

        .waitLib = "libxlua.so",        // 本作 Lua VM 在 libxlua.so（游戏启动后由 xLua 装载）
        .initDelayMs = 1500,            // 库映射后稍等，避开 xLua 初始化半程
        .initRetryMax = 300,            // 启动期重试上限
        .initRetryIntervalMs = 200,
        .tickIntervalMs = 200,

        .onLoad = nullptr,              // TODO: EarlyHook / 过检补丁 / 菜单 bootstrap 在此挂
        .tryInit = Lsxytly_TryInit,
        .isReady = Lsxytly_IsReady,
        .tick = Lsxytly_Tick,
        .onFeatureChanged = Lsxytly_OnFeatureChanged,
        .onValueChanged = Lsxytly_OnValueChanged,
        .onInputChanged = nullptr,      // 有 InputText/InputValue 才接
        .forceClear = Lsxytly_ForceClear,
        .onApplyPlayPatch = nullptr,    // 有 OTA 偏移热更才接
    };
    return &mod;
}
