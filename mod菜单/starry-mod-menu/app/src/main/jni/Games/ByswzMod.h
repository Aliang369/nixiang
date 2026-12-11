/* ================================================================
 *  ByswzMod.h — 冰原守卫者 1.5.2（TapTap）星光菜单
 *
 *  路线：Unity IL2CPP + tolua/LuaJIT。玩法主体在 1228 个 LuaJIT 字节码模块，
 *        静态分析结论见 10_docs/冰原守卫者/。
 *
 *  native 只做三件事：
 *    ① by-name 挂 libtolua.so 的 lua_gettop，捕获真实 lua_State 与 Lua 线程；
 *    ② 在 Lua 线程且 Game 全局已就绪时执行内嵌 Lua 补丁（幂等）；
 *    ③ 把菜单开关写入状态文件，由 Lua 侧 Game.Update 轮询。
 * ================================================================ */
#ifndef STARRY_BYSWZ_MOD_H
#define STARRY_BYSWZ_MOD_H

#include <jni.h>

// 功能位号：必须与 ByswzEntry.cpp 的 featureList 下标一一对应
enum ByswzFeat : int {
    BYSWZ_FEAT_INV = 1,   // Toggle_无敌（isGod + 本机 HP 锁定/受击短路）
    BYSWZ_FEAT_KILL = 2,  // Toggle_秒杀（怪物被命中即本机 enterDeath）
    BYSWZ_FEAT_SPD = 3,   // Slider_移动速度:1:5:1（RoAttr.MovSpd 倍率）
};

bool Byswz_TryInit(JavaVM* vm);
bool Byswz_IsReady();
void Byswz_OnFeatureChanged(int featNum, bool enabled);
void Byswz_OnValueChanged(int featNum, int value);
void Byswz_Tick(const bool* features, const int* values);
void Byswz_ForceClear();

#endif  // STARRY_BYSWZ_MOD_H
