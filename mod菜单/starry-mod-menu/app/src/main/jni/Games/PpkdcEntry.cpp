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
#include "PpkdcMod.h"

// 跑跑卡丁车 → ppkdc（全名拼音首字母：pao pao ka ding che）
// 功能范围：只做斌哥抓点（集气速度 + 提前跑 + 加速），三项共用 timeScale 底层值。
static const char* kPpkdc_Features[] = {
    "Category_竞速",          // 0
    "Slider_速度倍率:1:5",    // 1  PPKDC_FEAT_SPD      1→1.1x … 5→1.5x
    "Toggle_集气速度",        // 2  PPKDC_FEAT_CHARGE
    "Toggle_提前跑",          // 3  PPKDC_FEAT_PRESTART
    "Toggle_加速",            // 4  PPKDC_FEAT_ACCEL
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Ppkdc",
        .authGameId = "ppkdc",          // 跑跑卡丁车 → ppkdc
        .featureList = kPpkdc_Features,
        .featureCount = (int)(sizeof(kPpkdc_Features) / sizeof(kPpkdc_Features[0])),

        .waitLib = "libil2cpp.so",      // Unity IL2CPP；等库后再挂点（RVA 优先、按名兜底）
        .initDelayMs = 3000000,         // 3s（微秒）：避开 il2cpp 半初始化
        .initRetryMax = 120,            // 启动期重试上限；死锁案（如 gjc2）改 0 = Tick 懒加载
        .initRetryIntervalMs = 2000000,
        .tickIntervalMs = 200000,

        .onLoad = nullptr,              // TODO: EarlyHook / 过检补丁 / 菜单 bootstrap 在此挂
        .tryInit = Ppkdc_TryInit,
        .isReady = Ppkdc_IsReady,
        .tick = Ppkdc_Tick,
        .onFeatureChanged = Ppkdc_OnFeatureChanged,
        .onValueChanged = Ppkdc_OnValueChanged,
        .onInputChanged = nullptr,      // 有 InputText/InputValue 才接
        .forceClear = Ppkdc_ForceClear,
        .onApplyPlayPatch = nullptr,    // 有 OTA 偏移热更才接
    };
    return &mod;
}
