/* ================================================================
 *  跑跑卡丁车 1.48.2 · 定制版（ppkdc1）— 游戏模块头
 *
 *  与 PpkdcMod（原版 ppkdc）独立：不改原版文件、不共用 game_id。
 *  菜单：速度倍率 + 集气速度 + 无限防御 + 加速（去掉原版「提前跑」）。
 * ================================================================ */
#ifndef STARRY_PPKDC1_MOD_H
#define STARRY_PPKDC1_MOD_H

#include <jni.h>

// 功能位号：必须与 Ppkdc1Entry.cpp 的 featureList 数组下标一一对应
enum Ppkdc1Feat : int {
    PPKDC1_FEAT_SPD     = 1,  // Slider_速度倍率:1:5  → 1.1x..1.5x
    PPKDC1_FEAT_CHARGE  = 2,  // Toggle_集气速度
    PPKDC1_FEAT_DEFENSE = 3,  // Toggle_无限防御（替代原版「提前跑」）
    PPKDC1_FEAT_ACCEL   = 4,  // Toggle_加速
};

// 签名与 ModEntry.h 回调一致
bool Ppkdc1_TryInit(JavaVM* vm);
bool Ppkdc1_IsReady();
void Ppkdc1_OnFeatureChanged(int featNum, bool enabled);
void Ppkdc1_OnValueChanged(int featNum, int value);
void Ppkdc1_Tick(const bool* features, const int* values);
void Ppkdc1_ForceClear();

#endif  // STARRY_PPKDC1_MOD_H
