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
#include "Zwdzjs2Mod.h"

static const char* kZwdzjs2_Features[] = {
    "Category_战斗",      // 0
    "Toggle_无限阳光",    // 1  ZWDZJS2_FEAT_SUN
    "Toggle_放置无CD",    // 2  ZWDZJS2_FEAT_CD
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Zwdzjs2",
        .authGameId = "zwdzjs2",        // 后台 games.game_id：植物大战僵尸2
        .featureList = kZwdzjs2_Features,
        .featureCount = (int)(sizeof(kZwdzjs2_Features) / sizeof(kZwdzjs2_Features[0])),

        .waitLib = nullptr,              // libSrc 由 LaunchManager 晚加载，不能等 1s 轮询才装 AntiHack
        .initDelayMs = 0,               // 库映射后立即装 AntiHack 钩，避免启动竞态
        .initRetryMax = 120,
        .initRetryIntervalMs = 10000,   // 10ms 快轮询，抢在 LaunchManager 首次检查前装钩
        .tickIntervalMs = 200000,

        .onLoad = nullptr,              // 过检由 TryInit 在 libSrc 映射后安装
        .tryInit = Zwdzjs2_TryInit,
        .isReady = Zwdzjs2_IsReady,
        .tick = Zwdzjs2_Tick,
        .onFeatureChanged = Zwdzjs2_OnFeatureChanged,
        .onValueChanged = Zwdzjs2_OnValueChanged,
        .onInputChanged = nullptr,      // 有 InputText/InputValue 才接
        .forceClear = Zwdzjs2_ForceClear,
        .onApplyPlayPatch = nullptr,    // 有 OTA 偏移热更才接
    };
    return &mod;
}
