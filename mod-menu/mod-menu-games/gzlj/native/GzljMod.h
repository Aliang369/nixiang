#ifndef STARRY_GZLJ_MOD_H
#define STARRY_GZLJ_MOD_H

enum GzljFeat : int {
    GZLJ_FEAT_ATTR_VAL = 0,  // 修改属性（1–999999）
    GZLJ_FEAT_SPEED    = 1,  // 全局变速（1–10，1=原速）
};

bool Gzlj_TryInit();
bool Gzlj_IsReady();
void Gzlj_OnValueChanged(int featNum, int value);
void Gzlj_ForceClear();

#endif // STARRY_GZLJ_MOD_H
