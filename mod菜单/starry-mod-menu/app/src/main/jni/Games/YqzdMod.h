/* ================================================================
 *  遗弃之地 (com.hortor.yqzd) 0.1.70 TapTap — Cocos Creator 3.x
 *  功能位号：必须与 YqzdEntry.cpp 的 featureList 下标一一对应
 * ================================================================ */
#ifndef STARRY_YQZD_MOD_H
#define STARRY_YQZD_MOD_H

#include <jni.h>

enum YqzdFeat : int {
    YQZD_FEAT_CAT_BATTLE = 0,   // Category_战斗（占位）
    YQZD_FEAT_INV        = 1,   // Toggle_无敌
    YQZD_FEAT_DMG        = 2,   // Slider_伤害倍率:1:100
    YQZD_FEAT_ADFREE     = 3    // Toggle_免广告
};

bool Yqzd_TryInit(JavaVM* vm);
bool Yqzd_IsReady();
void Yqzd_Tick(const bool* features, const int* values);
void Yqzd_OnFeatureChanged(int featNum, bool enabled);
void Yqzd_OnValueChanged(int featNum, int value);
void Yqzd_ForceClear();

#endif  // STARRY_YQZD_MOD_H
