/* 霓虹深渊2（定制）— 星光菜单模块头 */
#ifndef STARRY_NHSY2DZ_MOD_H
#define STARRY_NHSY2DZ_MOD_H

#include <jni.h>

// 功能位号：必须与 Nhsy2DzMod.cpp 的 feature 数组下标一一对应
enum nhsy2dzFeat : int {
    NHSY2DZ_FEAT_INV  = 1,   // 无敌
    NHSY2DZ_FEAT_JUMP = 2,   // 无限跳
    NHSY2DZ_FEAT_WLV  = 3,   // 武器升级（按钮）
    NHSY2DZ_FEAT_CHAR = 4,   // 解锁全部角色
};
#define NHSY2DZ_FEAT_COUNT 5

bool nhsy2dz_TryInit(JavaVM* vm);
bool nhsy2dz_IsReady();
void nhsy2dz_OnFeatureChanged(int featNum, bool enabled);
void nhsy2dz_OnValueChanged(int featNum, int value);
void nhsy2dz_Tick(const bool* features, const int* values);
void nhsy2dz_ForceClear();

#endif  // STARRY_NHSY2DZ_MOD_H
