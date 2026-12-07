/* ================================================================
 *  QyymyxcsEntry — 契约与冒险：英雄传说 注册表入口
 *  game_id 推导: 契约与冒险英雄传说 → qyymyxcs（见 10_docs/契约与冒险英雄传说/game_id推导.md）
 * ================================================================ */
#include "ModEntry.h"
#include "QyymyxcsMod.h"

static const char* kQyymyxcs_Features[] = {
    "Category_功能",       // 0
    "Toggle_免广告",       // 1  QYYMYXCS_FEAT_NOAD（默认开）
    "Toggle_无敌",         // 2  QYYMYXCS_FEAT_INV
    "Toggle_秒杀",         // 3  QYYMYXCS_FEAT_SECKILL
    "Toggle_无限金币",     // 4  QYYMYXCS_FEAT_GOLD（持续：每 2s 走 添加金币）
    "Toggle_无限晶石",     // 5  QYYMYXCS_FEAT_GEM（持续：每 2s 走 添加晶石）
    "Toggle_无限积分",     // 6  QYYMYXCS_FEAT_POINT（持续：写入 广告商店数据.广告积分）
    "Toggle_黑市无限刷新", // 7  QYYMYXCS_FEAT_BLACKMARKET（StateMirror 主状态 7）
    "Toggle_无限签到",     // 8  QYYMYXCS_FEAT_SIGNIN（StateMirror 主状态 8）
    "Toggle_BOSS无限刷新", // 9  QYYMYXCS_FEAT_BOSSREFRESH（StateMirror 主状态 9）
};

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "Qyymyxcs",
        .authGameId = "qyymyxcs",
        .featureList = kQyymyxcs_Features,
        .featureCount = (int)(sizeof(kQyymyxcs_Features) / sizeof(kQyymyxcs_Features[0])),

        .waitLib = nullptr,             // Godot 引擎；功能在引擎侧应用
        .initDelayMs = 3000,
        .initRetryMax = 1,              // 拉一次 TryInit（只为打印就绪日志）
        .initRetryIntervalMs = 2000,
        .tickIntervalMs = 2000,         // 空 tick（状态由 StateMirror 落盘）

        .onLoad = nullptr,              // 无 EarlyHook 需求（引擎侧适配）
        .tryInit = Qyymyxcs_TryInit,
        .isReady = Qyymyxcs_IsReady,
        .tick = Qyymyxcs_Tick,
        .onFeatureChanged = Qyymyxcs_OnFeatureChanged,
        .onValueChanged = Qyymyxcs_OnValueChanged,
        .onInputChanged = nullptr,
        .forceClear = Qyymyxcs_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
