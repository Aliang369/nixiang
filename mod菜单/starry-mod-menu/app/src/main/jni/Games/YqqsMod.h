/* ================================================================
 *  星光菜单游戏模块 — 元气骑士 (com.ChillyRoom.DungeonShooter) 8.8.1 / vc80812
 *
 *  game_id = yqqs（元气骑士全名拼音首字母）
 *  引擎：Unity IL2CPP + HybridCLR（玩法在热更程序集 RGScript 内，解释执行）
 *  实现路线：APK Signing Block 载具（PPKD 内 Cargo + 框架 dex + 静态 STL so），
 *            游戏内走数据层直改（无 inline hook）。无限资源经 UiBridge 写
 *            SharedPreferences / ItemData 字典，射速经 AOT Animator.set_speed，
 *            其余直接写运行时字段；说明见 10_docs/元气骑士/元气骑士_8.8.1_星光版.md。
 *
 *  功能位号 = {Game}Entry.cpp featureList 下标（Category 占 0）
 * ================================================================ */
#ifndef STARRY_YQQS_MOD_H
#define STARRY_YQQS_MOD_H

#include <jni.h>

enum YqqsFeat : int {
    YQQS_FEAT_RES    = 1,   // Toggle_无限资源
    YQQS_FEAT_DMG    = 2,   // Slider_伤害倍率 (1-100)
    YQQS_FEAT_INV    = 3,   // Toggle_无敌
    YQQS_FEAT_SKILL  = 4,   // Toggle_无限技能
    YQQS_FEAT_MSPEED = 5,   // Slider_移速倍率 (1-3)
    YQQS_FEAT_FSPEED = 6,   // Slider_射速倍率 (1-10)
};

bool Yqqs_TryInit(JavaVM* vm);
bool Yqqs_IsReady();
void Yqqs_OnFeatureChanged(int featNum, bool enabled);
void Yqqs_OnValueChanged(int featNum, int value);
void Yqqs_Tick(const bool* features, const int* values);
void Yqqs_ForceClear();

#endif  // STARRY_YQQS_MOD_H
