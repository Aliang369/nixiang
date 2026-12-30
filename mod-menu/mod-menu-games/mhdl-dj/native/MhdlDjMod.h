/* 蛮荒大陆 1.0 Mono 功能模块接口。 */
#ifndef STARRY_MHDLDJ_MOD_H
#define STARRY_MHDLDJ_MOD_H
#include <jni.h>
enum MhdlDjFeat : int {
    MHDLDJ_FEAT_TERA = 1,
    MHDLDJ_FEAT_BOX = 2,
};
bool MhdlDj_TryInit(JavaVM* vm);
bool MhdlDj_IsReady();
void MhdlDj_OnFeatureChanged(int featNum,bool enabled);
void MhdlDj_OnValueChanged(int featNum,int value);
void MhdlDj_Tick(const bool* features,const int* values);
void MhdlDj_ForceClear();
#endif
