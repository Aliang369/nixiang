/* ================================================================
 *  DmcyMod.h — 盗墓长生印 3.3.8（Cocos2d-x / TapTap）菜单模块
 *
 *  依据：10_docs/盗墓长生印/路线锁定.md（斌哥改包抓点，原版 libcocos2dcpp.so 逐字节相同）
 *  形态：全部走 libcocos2dcpp.so 的导出符号 dlsym + Dobby inline hook，无 RVA 依赖
 * ================================================================ */
#ifndef STARRY_DMCY_MOD_H
#define STARRY_DMCY_MOD_H

#include <jni.h>

// 功能位号：与 DmcyEntry.cpp 的 featureList 下标一一对应
enum DmcyFeat : int {
    DMCY_FEAT_MONEY = 1,  // Toggle_金钱无限
    DMCY_FEAT_ZUAN  = 2,  // Toggle_钻石无限
    DMCY_FEAT_GM    = 3,  // Toggle_道具添加（= GM 面板显隐开关）
};

bool Dmcy_TryInit(JavaVM* vm);
bool Dmcy_IsReady();
void Dmcy_OnFeatureChanged(int featNum, bool enabled);
void Dmcy_OnValueChanged(int featNum, int value);
void Dmcy_Tick(const bool* features, const int* values);
void Dmcy_ForceClear();

#endif  // STARRY_DMCY_MOD_H
