/* ================================================================
 *  流放地牢 1.0 (com.lfdl.tap) — Cocos Creator3 / libcocos
 *  零 native hook：CocosJsBridge.evalOnGLThread 注入 JS，改 5 个原型挂点。
 *  挂点来自斌哥改包注入脚本（wb-lfdl-v4），语义不改，仅换开关通道为 mod_sw.txt。
 * ================================================================ */
#ifndef STARRY_LFDL_MOD_H
#define STARRY_LFDL_MOD_H

#include <jni.h>

enum LfdlFeat : int {
    LFDL_FEAT_INV = 1,   // 无敌
    LFDL_FEAT_DMG = 2,   // 伤害倍率滑块 1..100（1=原伤害）
    LFDL_FEAT_SPD = 3,   // 战斗速度滑块 1..5（1=原速）
    LFDL_FEAT_NOAD = 4,  // 免广告
};

void Lfdl_OnLoad(JavaVM* jvm);
bool Lfdl_TryInit(JavaVM* jvm);
bool Lfdl_IsReady();
void Lfdl_Tick(const bool* features, const int* values);
void Lfdl_OnFeatureChanged(int featNum, bool enabled);
void Lfdl_OnValueChanged(int featNum, int value);
void Lfdl_ForceClear();

#endif
