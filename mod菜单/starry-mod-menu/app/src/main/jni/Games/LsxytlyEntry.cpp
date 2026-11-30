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
    "Toggle_秒杀",          // 2  LSXYTLY_FEAT_KILL（打到的怪立即死）
    "Toggle_全屏秒杀",      // 3  LSXYTLY_FEAT_KILLALL
    "Toggle_技能无CD",      // 4  LSXYTLY_FEAT_NOCD
    "Slider_移速倍率:1:10", // 5  LSXYTLY_FEAT_SPEED（1=原速，2..10 倍）
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Lsxytly",
        .authGameId = "lsxyly",    // 蓝色星原：旅谣 -> L S X Y L Y（后台 games.game_id，勿与存量冲突）
        .featureList = kLsxytly_Features,
        .featureCount = (int)(sizeof(kLsxytly_Features) / sizeof(kLsxytly_Features[0])),

        // 本作 libxlua 只在「进战斗」时由 xLua 装载 ⇒ 不能 waitLib 死等（会把 mod 线程堵到 120s，
        // 期间 tick 不跑、开关不同步，载荷注入后读到的全是 false）。
        // 改为启动即进 tick：库一出现，tick 的 fallback 分支立即置 g_libReady 并装 veneer。
        .waitLib = nullptr,
        .initDelayMs = 1500000,         // 1.5s（单位＝微秒，见 ModEntry.h FW-22）
        .initRetryMax = 1,              // 启动只试一次，之后交给 Tick 懒加载（libxlua 进战斗才有）
        .initRetryIntervalMs = 200000,  // 200ms（微秒）
        .tickIntervalMs = 200000,       // 200ms（微秒；写 200 会变成 5000 tick/秒）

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
