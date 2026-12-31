/* ================================================================
 *  绿梦：时空之声 — 星光 per-game 壳（无 il2cpp hook）
 *
 *  1.1.4 起功能执行在 native 执行层 Games/LvmengBattle.cpp（Assembly-ACT 走
 *  HybridCLR DHE，不能改 DLL 元数据/方法表）；本壳负责：
 *    1) 向菜单注册 5 个功能项（featNum 与数组下标一一对应）
 *    2) 把开关/数值按契约写进
 *       /data/data/com.zhuziplay.lvmengnew.op/files/starry_lvmeng_state.txt
 *       （独立文件名，避开框架 StateMirror 的 starry_state.txt 通道）
 *  native 执行层通过 Lvmeng_GetState() 读内存态，不读文件；文件只作落盘记录。
 */
#ifndef STARRY_LVMENG_MOD_H
#define STARRY_LVMENG_MOD_H

#include <jni.h>

enum LvmengFeat : int {
    LVMENG_FEAT_CAT   = 0,  // Category_战斗（占下标，不参与执行）
    LVMENG_FEAT_HP    = 1,  // InputValue_0:自定义血量（默认 0 不生效）
    LVMENG_FEAT_SPD   = 2,  // Slider_全局变速:1:10:1（UI 1x..10x，内部 ×100）
    LVMENG_FEAT_DMG   = 3,  // Slider_伤害倍率:1:1000:1（UI 1x..1000x，内部 ×100）
    LVMENG_FEAT_SKILL = 4,  // Toggle_无限技能
    LVMENG_FEAT_JUMP  = 5,  // Toggle_无限跳跃
    LVMENG_FEAT_COUNT = 6,
};

bool Lvmeng_TryInit(JavaVM* vm);
bool Lvmeng_IsReady();
void Lvmeng_Tick(const bool* features, const int* values);
void Lvmeng_OnFeatureChanged(int featNum, bool enabled);
void Lvmeng_OnValueChanged(int featNum, int value);
void Lvmeng_OnInputChanged(int featNum, const char* text);
void Lvmeng_ForceClear();
/* 给 native 战斗执行层读取当前菜单状态（feat/value 各 LVMENG_FEAT_COUNT 项；
 * value 为菜单 UI 原始值：HP=输入值，SPD=1..10，DMG=1..1000）。 */
void Lvmeng_GetState(bool* features, int* values);

/* 新 mod-menu 私有 JNI 桥写入状态：hp=0 关闭；speed 1..10；dmg 1..1000；skill/jump 0/1。 */
void Lvmeng_SetExternalState(int hp, int speed, int dmg, bool skill, bool jump);

#endif  // STARRY_LVMENG_MOD_H
