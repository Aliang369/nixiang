/* ================================================================
 *  星光菜单游戏模块 — 标准骨架 v3.1（注册表版，复制后按 TODO 填空）
 *
 *  生成：bash mod菜单/starry-mod-menu/scripts/new_game_mod.sh {Game}
 *  产出四件套：{Game}Mod.h/.cpp + {Game}Entry.cpp + Android_{tag}.mk
 *  入口：MainModern.cpp（注册表模式；Main.cpp/GameConfig.h/公共 Android.mk 均零修改）
 *
 *  ⚠️ 防闪退设施已内置为代码，删任何一节都可能复现历史闪退：
 *    默认 0 hook（懒装）/ 双路径挂点 / RVA 漂移拒绝 / 幂等安装
 *    orig 必调 / reenter 防递归 / SafeWrite 校验写 / 类名缓存 / Tick 轻量
 *  v3.1 追加（见 .cpp §④，2026-10-02 疾风骑士 60.0.1 实战下沉）：
 *    并发装钩互斥（g_installMutex + double-check，防同址双 Dobby SIGSEGV）
 *    致命信号兜底（sigsetjmp 保护区 DobbyHookGuarded/ReadU32Guarded/RunGuarded
 *                  + sigaltstack 备用栈 + 链回旧处理器）
 *    槽位熔断（g_slotDead[]：炸过的槽位本次会话不再重试）
 *  铁律全文：docs/GAME_MOD_GUIDE.md + skill/re-implement/hook-rules.md
 * ================================================================ */
#ifndef STARRY_LSXYTLY_MOD_H
#define STARRY_LSXYTLY_MOD_H

#include <jni.h>

// 功能位号：必须与 {Game}Entry.cpp 的 featureList 数组下标一一对应
enum LsxytlyFeat : int {
    LSXYTLY_FEAT_INV     = 1,  // Toggle_无敌      → EM.SetHeroIgnoreHurt
    LSXYTLY_FEAT_KILL    = 2,  // Toggle_秒杀      → 打到的怪立即判死
    LSXYTLY_FEAT_KILLALL = 3,  // Toggle_全屏秒杀  → 遍历 EM.GetAllMonsters 全判死
    LSXYTLY_FEAT_NOCD    = 4,  // Toggle_技能无CD  → 清技能CD + SP回满
    LSXYTLY_FEAT_SPEED   = 5,  // InputValue_移速倍率 → SPEED_RATIO 强制值
};

// 签名与 ModEntry.h 回调一致（Cocos 系需要 vm 挂 evalString；Unity 系忽略）
bool Lsxytly_TryInit(JavaVM* vm);
bool Lsxytly_IsReady();
void Lsxytly_OnFeatureChanged(int featNum, bool enabled);
void Lsxytly_OnValueChanged(int featNum, int value);
void Lsxytly_Tick(const bool* features, const int* values);
void Lsxytly_ForceClear();

#endif  // STARRY_LSXYTLY_MOD_H
