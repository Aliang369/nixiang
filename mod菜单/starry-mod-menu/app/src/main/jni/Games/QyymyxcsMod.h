/* ================================================================
 *  QyymyxcsMod — 契约与冒险：英雄传说（Godot fork AOT）星光模块
 *
 *  本游戏是 Godot（GDScript AOT，GDAOTENC 容器），玩法逻辑在引擎侧，
 *  因此本模块**不做 native 挂点**：菜单只负责出 UI 与落状态，
 *  状态由框架写入 filesDir/starry_state.txt（StateMirror），
 *  引擎侧适配脚本 starry_engine.gd（autoload）读取后调用官方接口：
 *    - 免广告: Main._本机免广告 + @免广告_getter 旁路（游戏自带免广告路径）
 *    - 无敌/秒杀: 战斗处理器.减少气血 语义（引擎侧拦截，走 token 流已知签名）
 *    - 金币/晶石/积分: GameServe.添加金币/添加晶石/添加广告积分（hash 自动同步）
 *  先例：10_docs/模拟三国城/模拟三国城_1.09_实现.md（同引擎星光版）
 *  ================================================================ */
#ifndef STARRY_QYYMYXCS_MOD_H
#define STARRY_QYYMYXCS_MOD_H

#include <jni.h>

// 功能位号：必须与 QyymyxcsEntry.cpp 的 featureList 数组下标一一对应
// 下标 0 = Category_功能（Category_ 占位）
enum QyymyxcsFeat : int {
    QYYMYXCS_FEAT_NOAD   = 1,  // Toggle_免广告
    QYYMYXCS_FEAT_INV    = 2,  // Toggle_无敌
    QYYMYXCS_FEAT_SECKILL= 3,  // Toggle_秒杀
    QYYMYXCS_FEAT_GOLD   = 4,  // Toggle_无限金币
    QYYMYXCS_FEAT_GEM    = 5,  // Toggle_无限晶石
    QYYMYXCS_FEAT_POINT  = 6,  // Toggle_无限积分
    QYYMYXCS_FEAT_BLACKMARKET = 7,  // Toggle_黑市无限刷新（StateMirror 主状态 7）
    QYYMYXCS_FEAT_SIGNIN      = 8,  // Toggle_无限签到（StateMirror 主状态 8）
    QYYMYXCS_FEAT_BOSSREFRESH = 9,  // Toggle_BOSS无限刷新（StateMirror 主状态 9）
};

bool Qyymyxcs_TryInit(JavaVM* vm);
bool Qyymyxcs_IsReady();
void Qyymyxcs_OnFeatureChanged(int featNum, bool enabled);
void Qyymyxcs_OnValueChanged(int featNum, int value);
void Qyymyxcs_Tick(const bool* features, const int* values);
void Qyymyxcs_ForceClear();

#endif  // STARRY_QYYMYXCS_MOD_H
