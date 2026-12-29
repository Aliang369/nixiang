#ifndef ZJMC_MOD_H
#define ZJMC_MOD_H

enum ZjmcFeat : int {
    ZJMC_FEAT_SECKILL = 1,
    ZJMC_FEAT_INVINCIBLE = 2,
    ZJMC_FEAT_AOE_KILL = 3,
    ZJMC_FEAT_NO_CD = 4,
    ZJMC_FEAT_NO_AD = 5,
};

bool Zjmc_TryInit();
bool Zjmc_IsReady();
void Zjmc_OnFeatureChanged(int featNum, bool enabled);
void Zjmc_OnValueChanged(int featNum, int value);
void Zjmc_Tick(const bool* features);
void Zjmc_ForceClear();

#endif // ZJMC_MOD_H
