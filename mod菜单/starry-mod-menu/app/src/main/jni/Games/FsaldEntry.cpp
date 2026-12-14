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
#include "FsaldMod.h"

// 用户点名单（2026-12-13）：伤害倍率 / 无敌 / 无限技能（无CD+无限蓝，同一项）。
// 本轮仅配置通道：默认全关、倍率中性 1；min/max/默认为**当前配置选择（可调）**，
// 非框架硬限制、非用户规定；后续按需直接改此处常量即可。
static const char* kFsald_Features[] = {
    "Category_战斗",              // 0  分组
    "Toggle_无敌",                // 1  FSALD_FEAT_INV（默认关）
    "Toggle_无限技能",            // 2  FSALD_FEAT_INF_SKILL（默认关；=无CD+无限蓝同一项）
    "SeekBar_伤害倍率_1_100_1",   // 3  FSALD_FEAT_DMG（中性 1）
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Fsald",
        .authGameId = "fsald",          // 封神阿拉德 → 全名首字母 fsald（2026-12-13 核验：全仓无冲突）
        .featureList = kFsald_Features,
        .featureCount = (int)(sizeof(kFsald_Features) / sizeof(kFsald_Features[0])),

        // 候选（仅为冒烟构建接线，**未经验证**）：Mono 路由 "libmono.so"；
        // 若玩法层实际落在 xLua（包内有 libxlua.so）则改 "libxlua.so"。等玩法层定位结论再定。
        .waitLib = "libmono.so",
        .initDelayMs = 2000000,            // 等库后延迟（避开 il2cpp/HybridCLR 半初始化；实测再调）
        .initRetryMax = 120,            // 启动期重试上限；死锁案（如 gjc2）改 0 = Tick 懒加载
        .initRetryIntervalMs = 2000000,
        .tickIntervalMs = 200000,

        .onLoad = nullptr,              // TODO: EarlyHook / 过检补丁 / 菜单 bootstrap 在此挂
        .tryInit = Fsald_TryInit,
        .isReady = Fsald_IsReady,
        .tick = Fsald_Tick,
        .onFeatureChanged = Fsald_OnFeatureChanged,
        .onValueChanged = Fsald_OnValueChanged,
        .onInputChanged = nullptr,      // 有 InputText/InputValue 才接
        .forceClear = Fsald_ForceClear,
        .onApplyPlayPatch = nullptr,    // 有 OTA 偏移热更才接
    };
    return &mod;
}
