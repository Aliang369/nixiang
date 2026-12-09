/* ================================================================
 *  ZmxyPatchJs.h — 造梦西游战斗 JS 拼接体（明文常量）
 *
 *  被 ZmxyMod.cpp 的 se::ScriptEngine::evalString hook 使用：
 *  命中锚点后在运行时把下面两段插入游戏战斗脚本，再交回原 eval。
 *
 *  ★ 占位符 %s = JS 侧门控类（ZMXY_JS_ACT）。这段 JS 在游戏进程里被
 *    Cocos 的 JS 引擎解析，语法错会让整份战斗脚本 eval 失败——
 *    因此外科脚本 surgical_zmxy_1.1.0.sh 会用 node --check 对
 *    「替换占位符后的拼接体」做语法关（pre_install_gate 查1 同源）。
 *
 *  门控链路：JS jsb.reflection → com.xm4399.zm6.AppActivity.get_ret/get_val
 *            → com.starry.magic.cocos.ZmxyHooks（classes7.dex）
 * ================================================================ */
#pragma once

// JS 侧门控类全限定名（由外科包在 AppActivity 里补静态转发方法）
#define ZMXY_JS_ACT "com.xm4399.zm6.AppActivity"

// 幂等标记：脚本里已含本前缀（重载/二次拼接）时直通，不重复插桩
static const char* kZmxyJsMarker = "starry_zmxy_";

/* ----------------------------------------------------------------
 * 伤害倍率（滑块 1..100）+ 无敌
 *   插入位置：承伤函数头 `if (0 == e || this.isDead()) return 0;` 之后
 *   语义：this = 受击对象，e = 伤害（负数即掉血）
 *     · 受击方与主玩家同营 → get_ret(2)=无敌 → return 0（免疫）
 *     · 异营（打敌人）        → get_val(1)=倍率 → e *= 倍率
 * ---------------------------------------------------------------- */
static const char* kZmxyDmgHookFmt = R"ZMXYJS(
/*starry_zmxy_dmg*/ if (e < 0 && this.mGameLogic && this.mGameLogic.getMainPlayer && "undefined" != typeof jsb && jsb.reflection) { try { var _mp = this.mGameLogic.getMainPlayer(0); if (_mp) { if (this.mCamp == _mp.mCamp) { if (jsb.reflection.callStaticMethod("%s","get_ret","(I)Z",2)) return 0; } else { var _mul = jsb.reflection.callStaticMethod("%s","get_val","(I)I",1) | 0; if (_mul > 1) e = e * _mul; } } } catch (_e) {} } )ZMXYJS";

/* ----------------------------------------------------------------
 * 无限技能（无 CD + 不耗蓝）
 *   插入位置：释放技能前置校验 `... !isCanReleaseSkill()) return "1";` 之前
 *   语义：逐帧缓存一次反射查询（mGameTimeFrame 变更才重读）；
 *         trueSkill 时把 mPlayer.mProp 回灌满蓝（2026-12-09 静态核实：
 *         蓝条在 mProp.setMp/getMaxMp，旧写法打在实体上不生效）并清
 *         mCtrlMgr.mRetCountSkillComsumeMp，随后 return null 放行（跳过 CD）
 * ---------------------------------------------------------------- */
static const char* kZmxySkillHookFmt = R"ZMXYJS(
/*starry_zmxy_uls*/ if (this.mPlayer && this.mPlayer.isPlayer && this.mGameLogic) { var _f = this.mGameLogic.mGameTimeFrame; if (this.__ulsF !== _f) { this.__ulsF = _f; this.__uls = false; try { if ("undefined" != typeof jsb && jsb.reflection) this.__uls = !!jsb.reflection.callStaticMethod("%s","get_ret","(I)Z",3); } catch (_e) {} } if (this.__uls) { try { var _mp = this.mPlayer.mProp; if (_mp && _mp.setMp) { var _v = 999999; try { if (_mp.getMaxMp) _v = _mp.getMaxMp(); } catch (_m) {} if (!(_v > 0)) _v = 999999; _mp.setMp(_v); } if (this.mRetCountSkillComsumeMp) { this.mRetCountSkillComsumeMp.per = 0; this.mRetCountSkillComsumeMp.val = 0; } } catch (_m2) {} return null; } } )ZMXYJS";

/* ----------------------------------------------------------------
 *  数据正常化（对齐造梦无双 1.34 的 nocap/timepad/killtime/nocheat）
 *  目的：倍率/无敌/无限技能生效时，结算上报的伤害与耗时仍像正常局。
 * ---------------------------------------------------------------- */

/* ① 伤害不溢出：mUidDamageRecord（结算 uidDamages）累加前，
 *    单次伤害最多夹到受击方「当前血量」。只在倍率 >1 时生效；
 *    只改上报/实际扣血，不改飘字（_ 仍在夹取前赋值）。 */
static const char* kZmxyNoCapHookFmt = R"ZMXYJS(
/*starry_zmxy_nocap*/ try { if (-e > 0) { var _g = this.mGameLogic, _f = _g.mGameTimeFrame; if (_g.__zmxyMulF !== _f) { _g.__zmxyMulF = _f; _g.__zmxyMul = 1; try { if ("undefined" != typeof jsb && jsb.reflection) _g.__zmxyMul = jsb.reflection.callStaticMethod("%s","get_val","(I)I",1) | 0; } catch (_me) {} } if (_g.__zmxyMul > 1) { var _hp = this.mProp.getHp(); if (_hp >= 0 && -e > _hp) e = -_hp; } } } catch (_ncp) {} )ZMXYJS";

/* ② 结算时长补齐：doValGameSettle 入口把 mGameTimeSumFrame/mGameTimeFrame/
 *    mGameDealFrameCount 同步补到最短时长（默认 90s，window.__starryZmxyMinSettle
 *    可覆盖），并补齐 mSingleOperaReconrd，避免 time/settleTime/useFrame/
 *    dealFrameCount/frames 互相矛盾。默认 30 帧 = 1 秒（与 settleTime 同口径）。 */
static const char* kZmxyTimePadHookFmt = R"ZMXYJS(
/*starry_zmxy_timepad*/ try { if ("undefined" != typeof jsb && jsb.reflection && this.mGameLogic) { var _A = "%s"; var _m = jsb.reflection.callStaticMethod(_A,"get_val","(I)I",1) | 0; var _on = _m > 1 || jsb.reflection.callStaticMethod(_A,"get_ret","(I)Z",2) || jsb.reflection.callStaticMethod(_A,"get_ret","(I)Z",3); if (_on) { var _g = this.mGameLogic, _min = window.__starryZmxyMinSettle || 90; var _cur = Math.floor((_g.mGameTimeSumFrame || 0) / 30); if (_cur < _min) { var _nd = _min * 30 - (_g.mGameTimeSumFrame || 0); _g.mGameTimeSumFrame = (_g.mGameTimeSumFrame || 0) + _nd; _g.mGameTimeFrame = (_g.mGameTimeFrame || 0) + _nd; _g.mGameDealFrameCount = (_g.mGameDealFrameCount || 0) + _nd; var _fr = this.mFightScene && this.mFightScene.mSingleOperaReconrd; if (_fr && _fr.length < _min * 30) { var _fp = _min * 30 - _fr.length; for (var _fi = 0; _fi < _fp; _fi++) { _fr.push([]); } } console.log("[Zmxy] timepad " + _cur + "s -> " + _min + "s frames=" + (_fr ? _fr.length : -1)); } } } } catch (_tp) {} )ZMXYJS";

/* ③ Boss 击杀时间对齐：killTime 不得远早于总时长（默认取 settleTime 的 70%），
 *    否则「10 秒杀 Boss + 90 秒通关」自相矛盾。 */
static const char* kZmxyKillTimeHookFmt = R"ZMXYJS(
/*starry_zmxy_killtime*/ try { if ("undefined" != typeof jsb && jsb.reflection) { var _A = "%s"; var _m = jsb.reflection.callStaticMethod(_A,"get_val","(I)I",1) | 0; var _on = _m > 1 || jsb.reflection.callStaticMethod(_A,"get_ret","(I)Z",2) || jsb.reflection.callStaticMethod(_A,"get_ret","(I)Z",3); if (_on && e.settleTime > 0) { var _kt = Math.floor(e.settleTime * 0.7); if ((e.killTime || 0) < _kt) e.killTime = _kt; } } } catch (_ktx) {} )ZMXYJS";

/* ④ 反举报：copyHandler.addCheat 直接置空（对齐造梦无双 nocheat）。 */
static const char* kZmxyNoCheatHook = "/*starry_zmxy_nocheat*/ return; ";
