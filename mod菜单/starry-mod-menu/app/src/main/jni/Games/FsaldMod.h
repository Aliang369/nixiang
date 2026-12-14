/* ================================================================
 *  星光菜单游戏模块 — 封神阿拉德（现代注册表版）
 *  枚举与配置快照 C ABI（只读）——与本文件实现 FsaldMod.cpp 对齐。
 * ================================================================ */
#ifndef STARRY_FSALD_MOD_H
#define STARRY_FSALD_MOD_H

#include <jni.h>

// 功能位号：必须与 FsaldEntry.cpp 的 featureList 数组下标一一对应
enum FsaldFeat : int {
    FSALD_FEAT_INV = 1,        // Toggle_无敌（默认关）
    FSALD_FEAT_INF_SKILL = 2,  // Toggle_无限技能（无CD+无限蓝同一项；默认关）
    FSALD_FEAT_DMG = 3,        // SeekBar_伤害倍率（中性 1）
};

// 签名与 ModEntry.h 回调一致（Cocos 系需要 vm 挂 evalString；Unity 系忽略）
bool Fsald_TryInit(JavaVM* vm);
bool Fsald_IsReady();
void Fsald_OnFeatureChanged(int featNum, bool enabled);
void Fsald_OnValueChanged(int featNum, int value);
void Fsald_Tick(const bool* features, const int* values);
void Fsald_ForceClear();

// ── 配置快照 C ABI（只读；版本化；无分配/无 C++ 对象/无异常跨界）────────
//  注：各字段为独立 atomic 读取，**非事务性一致快照**（见 FsaldMod.cpp 注释）。
#define FSALD_CFG_ABI_VERSION 1u
#define FSALD_CFG_MAGIC       0x46534C44u  // 'FSLD'

#ifdef __cplusplus
extern "C" {
#endif

// 位编码：bits[31:16]=接口版本；bits[15:8]=伤害倍率；bit0=无敌；bit1=无限技能
unsigned int Fsald_ConfigSnapshotBits(void);

// 调用方传入固定布局结构：out->size 必须等于 sizeof(FsaldCfgSnapshot)；
// 返回 0=成功（填充 magic/version/dmg/inv/inf），-1=参数非法/size 不匹配
struct FsaldCfgSnapshot {
    unsigned int magic;    // 由本接口写入 FSALD_CFG_MAGIC
    unsigned int size;     // 调用方先填 sizeof(FsaldCfgSnapshot)
    unsigned int version;  // FSALD_CFG_ABI_VERSION
    int          dmg;      // 1..100（中性 1）
    int          inv;      // 0/1
    int          inf;      // 0/1
};
int Fsald_ConfigSnapshotStruct(unsigned int expect_size, struct FsaldCfgSnapshot* out);

#ifdef __cplusplus
}
#endif

#endif  // STARRY_FSALD_MOD_H
