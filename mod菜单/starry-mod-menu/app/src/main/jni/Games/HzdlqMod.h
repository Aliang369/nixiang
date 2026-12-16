/* ================================================================
 *  黑子的篮球：街头对决 (com.dyyfgame.kuroko.cn 1.601.1608.0 / vc1608) — 游戏模块
 *  game_id = hzdlq（黑h 子z 的d 篮l 球q 街头对决；虚词「的」计入，与 bjdwxcf 同口径）
 *
 *  生成：bash mod菜单/starry-mod-menu/scripts/new_game_mod.sh 黑子的篮球 hzdlq
 *        随后按 TODO 填（骨架 v3.1 的防闪退设施原样保留，见 .cpp §④）
 *
 *  本轮范围：① 无限技能无冷却 ② 投篮命中必进。
 *   无CD 挂点 = SkillStatus.get_isReady()（CanTriggerSkill 的最终判定门：status==1 && !forbiden）；
 *     旧的 PlayerSkillInputData.get_realCooldownTime 只是数据字段，实测 hook 后技能照常进 CD。
 *   必进落点 = CalShootRate 内 0x35B0B3C 的分支（ON = b 0x35B0B94 恒走进球分支，已实测生效）。
 *   ★ 已知难点（前序侦察）：运行时 libil2cpp.so 的导出方法表（methodPointer slot）
 *     由壳/热更回填，静态 methodPointer 指向 0x34FE9A8 那段 xLua 分派桩；真函数体在
 *     0x34FEA00（ldr w0,[x19,#0x1c]; ret）。⇒ 本模块用「动态取 MethodInfo→methodPointer」
 *     的按名路径，并在装钩前跑入口指纹（明文锚点 + 结构兜底，hook-rules §24）。
 * ================================================================ */
#ifndef STARRY_HZDLQ_MOD_H
#define STARRY_HZDLQ_MOD_H

#include <jni.h>

// 功能位号：必须与 黑子的篮球Entry.cpp 的 featureList 数组下标一一对应
enum HzdlqFeat : int {
    HZDLQ_FEAT_NOCD = 1,   // Toggle_无限技能无冷却
    HZDLQ_FEAT_GOAL = 2,   // Toggle_投篮命中必进
};

// 签名与 ModEntry.h 回调一致（Cocos 系需要 vm 挂 evalString；Unity 系忽略）
bool Hzdlq_TryInit(JavaVM* vm);
bool Hzdlq_IsReady();
void Hzdlq_OnFeatureChanged(int featNum, bool enabled);
void Hzdlq_OnValueChanged(int featNum, int value);
void Hzdlq_Tick(const bool* features, const int* values);
void Hzdlq_ForceClear();

#endif  // STARRY_HZDLQ_MOD_H
