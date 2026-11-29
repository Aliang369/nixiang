/* ================================================================
 *  雷霆战机：集结 1.30.5 (com.a5game.ltzj.jj) — Cocos Creator3 / libcocos
 *
 *  1.30.5 口径（2026-11-29 实测）：
 *   - ACE 未改、无延迟杀；菜单由 classes2.dex 注入的 Strap 拉起
 *   - 玩法全部走 JS 源码级改写（evalString），零 native hook / 零 Dobby
 * ================================================================ */
#ifndef STARRY_LTZJ_MOD_H
#define STARRY_LTZJ_MOD_H

#include <jni.h>

enum LtzjFeat : int {
    LTZJ_FEAT_DMG100     = 1,  // 伤害倍率滑块（1..100，1=原伤害）
    LTZJ_FEAT_INVINCIBLE = 2,  // 无敌
    LTZJ_FEAT_NO_AD      = 3,  // 免广告（TopOn 激励视频）
    LTZJ_FEAT_SPEED      = 4,  // 战斗速度滑块（1..10，1=原速）
};

void Ltzj_OnLoad(JavaVM* jvm);
bool Ltzj_TryInit(JavaVM* jvm);
bool Ltzj_IsReady();
void Ltzj_Tick(const bool* features, const int* values);
void Ltzj_OnFeatureChanged(int featNum, bool enabled);
void Ltzj_OnValueChanged(int featNum, int value);
void Ltzj_ForceClear();

#endif
