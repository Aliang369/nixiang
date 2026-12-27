/* ================================================================
 *  战魂铭人 3.9.0（com.chillyroom.zhmr.yw / vc20690 / hotfix 3.9.0.2）
 *  zhmr 私有工程 · 星光菜单 native 桥
 *
 *  实现路径（沿 3.5.0–3.8.0 已验证结论，3.9.0 复核＝零漂移）：
 *    - 0 Dobby hook / 0 runtime_invoke：HybridCLR 解释器不走 MethodInfo.methodPointer，
 *      且从非 il2cpp 线程调解释器会 SIGSEGV（3.5.0 tombstone 实锤）。
 *    - 全部功能＝运行时按名解析类/字段 + 进程内安全读 + 直写（process_vm_readv 兜底）。
 *    - 菜单侧通过 JNI 状态桥（Java_com_starry_magic_zhmr_ZhmrHooks_nativeSync）下发，
 *      由 libstarry_magic.so 的 JNI_OnLoad + RegisterNatives 绑定，worker 每 200ms 调 tick。
 *
 *  功能位号与 head 顺序必须与 host 侧 StarlightCatalog 的 8 项一致。
 * ================================================================ */
#ifndef ZHMR_MOD_H
#define ZHMR_MOD_H

#include <jni.h>

// 菜单 8 项功能位号（1 起，与 StarlightCatalog 逻辑顺序一一对应；非数组下标）
enum ZhmrFeat : int {
    ZHMR_FEAT_INDEX_BASE = 0,   // 占位：位号从 1 开始，避免与 0 混淆
    ZHMR_FEAT_GOD      = 1,     // 无敌（主角免伤锁血）
    ZHMR_FEAT_ONEHIT   = 2,     // 秒杀（敌人 0.1 血 + 破盾）
    ZHMR_FEAT_SKILL    = 3,     // 无限技能（CD 恒结束 + 次数补满）
    ZHMR_FEAT_COIN     = 4,     // 局内无限金币（heroBackpack[coin_base]）
    ZHMR_FEAT_CURRENCY = 5,     // 无限货币（三石 9999）
    ZHMR_FEAT_ITEMS    = 6,     // 无限道具（高封号操作，其它 999）
    ZHMR_FEAT_UNLOCK   = 7,     // 解锁全角色与技能
    ZHMR_FEAT_SKIN     = 8,     // 解锁全皮肤
    ZHMR_FEAT_COUNT    = 9,     // 数组长度（下标 1..8 有效）
};

/** 等待 libil2cpp + 热更类就绪后按名解析类/字段（一次性，SafeProbe 仅此处） */
bool Zhmr_TryInit();

bool Zhmr_IsReady();

/** 菜单开关变化 */
void Zhmr_OnFeatureChanged(int featNum, bool enabled);

/** zhmr 无 Slider，保留契约空实现 */
void Zhmr_OnValueChanged(int featNum, int value);

/**
 * 主循环调用（native worker 每 200ms）。
 * 只做：同步开关 + 低频重放经济/解锁；禁扫堆 / 禁 SafeProbe。
 * features 数组下标 1..ZHMR_FEAT_COUNT-1 有效。
 */
void Zhmr_Tick(const bool* features);

/** 退出菜单 / 授权失效：全部开关与待办复位 */
void Zhmr_ForceClear();

/** 开始 native worker（JNI_OnLoad 后由 Zhmr_Start 拉起） */
void Zhmr_Start();

/** 停止 native worker（菜单 close 时调用，幂等） */
void Zhmr_Stop();

#endif  // ZHMR_MOD_H
