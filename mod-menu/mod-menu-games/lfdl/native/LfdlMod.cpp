// 流放地牢 (com.lfdl.tap) — 游戏私有 JNI 状态桥与 JS 补丁载体。
// JS 的实际执行由 LfdlJsBridge 投递到 Cocos 游戏线程；本库不挂钩 native 符号。
#include <jni.h>
#include <android/log.h>
#include <atomic>

#define LFDL_LOG_TAG "Lfdl"
#define LFDL_LOGI(...) __android_log_print(ANDROID_LOG_INFO, LFDL_LOG_TAG, __VA_ARGS__)

static std::atomic<int> g_dmg{1};
static std::atomic<int> g_inv{0};
static std::atomic<int> g_speed{1};
static std::atomic<int> g_noad{0};
static std::atomic<int> g_ik{0};

static const char* kPatchJsFmt = R"JS(
(function(){
if(window.__STARRY_L)return;window.__STARRY_L=1;
function on(i){try{var M=window.MOD;return !!(M&&M['feature'+i])}catch(e){return false}}
function mul(){try{var v=(window.MOD&&window.MOD.dmg)|0;return v>1000?1000:(v<1?1:v)}catch(e){return 1}}
function spd(){try{var v=(window.MOD&&window.MOD.spd)|0;return v>5?5:(v<1?1:v)}catch(e){return 1}}
function ikOn(){try{var M=window.MOD;return !!(M&&M.ik)}catch(e){return false}}
function mods(){try{var S=(typeof System!=='undefined'&&System)?System:window.System;return (S&&S.entries)?S.entries():null}catch(e){return null}}
function find(n){var it=mods();if(!it)return null;try{if(typeof it.forEach==='function'){var h=null;it.forEach(function(v,k){if(k===n)h=v});return h}var r=it[Symbol.iterator](),x;while(!(x=r.next()).done){if(x.value[0]===n)return x.value[1]}}catch(e){}return null}
function wrap(C,m,mk,f){try{var p=C&&C.prototype;if(!p)return false;var o=p[m];if(typeof o!=='function'||o[mk])return false;var w=f(o);w[mk]=1;p[m]=w;return true}catch(e){return false}}
function has(C,m,mk){try{return !!(C&&C.prototype&&C.prototype[m]&&C.prototype[m][mk])}catch(e){return false}}
var WREF=null,HCOMP=null,ACOMP=null,D={};
function comps(){var m=find('chunks:///_virtual/CombatComponents.ts');if(m){if(m.BattleHealthComponent)HCOMP=m.BattleHealthComponent;if(m.BattleActorComponent)ACOMP=m.BattleActorComponent}}
function team(w,id){try{comps();if(!w||!w.scene||id==null||!ACOMP)return null;var e=w.scene.findEntityById(id);if(!e)return null;var a=e.getComponent(ACOMP);if(!a)return null;return (a.team==='player'||a.team==='enemy')?a.team:null}catch(e){return null}}
function pidOf(w){try{var p=w?w.playerEntityId:null;if(p==null)p=WREF?WREF.playerEntityId:null;return p==null?null:p}catch(e){return null}}
function sides(w,src,tgt){var pid=pidOf(w),dP=false,aP=false;if(pid!=null){dP=(tgt===pid);aP=(src===pid);if(dP&&team(w,tgt)==='enemy')dP=false;if(aP&&team(w,src)==='enemy')aP=false}else{var dt=team(w,tgt),st=team(w,src);dP=(dt==='player');aP=(st==='player')}return {dP:dP,aP:aP}}
function guard(){try{if(!on(1)||!WREF||!WREF.scene)return;comps();var pid=pidOf(WREF);if(pid==null)return;var e=WREF.scene.findEntityById(pid);if(!e)return;var h=HCOMP?e.getComponent(HCOMP):null;if(!h||typeof h.currentHealth!=='number')return;if(h.currentHealth<h.maxHealth){h.currentHealth=h.maxHealth;h.dead=false}if(h.currentShield<0)h.currentShield=0}catch(e){}}
function dmgM(){var m=find('chunks:///_virtual/SideScrollBattleSystems.ts');if(!m||!m.DamageApplicationSystem)return;
if(!has(m.DamageApplicationSystem,'applyResolution','__s')){D.dmg=wrap(m.DamageApplicationSystem,'applyResolution','__s',function(f){return function(world,evt,atk,def,res){try{
if(res&&res.outcome==='applied'&&def){var s=sides(world,evt?evt.sourceEntityId:null,evt?evt.targetEntityId:null),n=mul();
if(on(1)&&s.dP){res.finalDamage=0;res.healthDamage=0;res.appliedDamage=0;res.overkillDamage=0;res.shieldDamage=0;res.universalShieldDamage=0;res.elementShieldDamage=0;res.elementShieldConsumptions=[];res.executionDamage=0;res.executed=false;res.lifeStealHealing=0;res.lifeStealBaseDamage=0;res.revivalHealth=0;res.defenderHealthAfter=def.currentHealth;res.defenderShieldAfter=def.currentShield}
else if(s.aP&&ikOn()){
var th=(typeof def.currentHealth==='number'&&isFinite(def.currentHealth)&&def.currentHealth>0)?def.currentHealth:0,tsh=(typeof def.currentShield==='number'&&isFinite(def.currentShield)&&def.currentShield>0)?def.currentShield:0,hitk=th+tsh;
if(hitk>0){var ohp=(typeof res.healthDamage==='number'&&isFinite(res.healthDamage))?res.healthDamage:0;
res.finalDamage=hitk;res.healthDamage=th;res.shieldDamage=hitk-th;res.appliedDamage=hitk;res.overkillDamage=0;res.defenderHealthAfter=0;res.defenderShieldAfter=0;
if(res.lifeStealHealing>0&&atk&&atk.maxHealth&&ohp>0){var rooms=Math.max(0,atk.maxHealth-atk.currentHealth),nk=Math.min(rooms,Math.round(res.lifeStealHealing*(th/ohp)));res.lifeStealHealing=nk;res.attackerHealthAfter=atk.currentHealth+nk}}}
else if(n>1&&s.aP&&!ikOn()){var hp=(typeof res.healthDamage==='number'&&isFinite(res.healthDamage))?res.healthDamage:0,nf=(typeof res.finalDamage==='number'&&isFinite(res.finalDamage))?res.finalDamage:0;
if(nf>0||hp>0){var sh=(typeof res.shieldDamage==='number'&&isFinite(res.shieldDamage))?res.shieldDamage:0,nfin=nf*n,nhp=Math.min(Math.max(0,def.currentHealth),hp*n);
res.finalDamage=nfin;res.healthDamage=nhp;res.appliedDamage=nhp+sh;res.overkillDamage=Math.max(0,nfin-nhp-sh);res.defenderHealthAfter=def.currentHealth-nhp;
if(res.lifeStealHealing>0&&atk&&atk.maxHealth){var room=Math.max(0,atk.maxHealth-atk.currentHealth);res.lifeStealHealing=Math.min(room,Math.round(res.lifeStealHealing*n));res.attackerHealthAfter=atk.currentHealth+res.lifeStealHealing}}}}
}catch(e){}return f.apply(this,arguments)}})}
if(m.DeathSystem&&!has(m.DeathSystem,'update','__s')){D.death=wrap(m.DeathSystem,'update','__s',function(f){return function(){try{if(on(1))guard()}catch(e){}return f.apply(this,arguments)}})}
}
function clockM(){var m=find('chunks:///_virtual/FixedStepClock.ts');if(!m||!m.FixedStepClock)return;
if(!has(m.FixedStepClock,'advance','__s')){D.clock=wrap(m.FixedStepClock,'advance','__s',function(f){return function(dt,cb){try{var sm=spd();if(sm>1&&typeof dt==='number'&&isFinite(dt)&&dt>0)return f.call(this,dt*sm,cb)}catch(e){}return f.apply(this,arguments)}})}
}
function adM(){var m=find('chunks:///_virtual/SdkRewardAdGuard.ts');if(!m||!m.SdkRewardAdGuard)return;
if(!m.SdkRewardAdGuard.__s){var sf=m.SdkRewardAdGuard.show;if(typeof sf==='function'){m.SdkRewardAdGuard.show=function(){try{if(on(4)){return true}}catch(e){}return sf.apply(this,arguments)};m.SdkRewardAdGuard.__s=1;D.ad=1}}}
function worldM(){var m=find('chunks:///_virtual/SideScrollBattleWorld.ts');if(!m||!m.SideScrollBattleWorld)return;
if(!has(m.SideScrollBattleWorld,'fixedUpdate','__s')){D.world=wrap(m.SideScrollBattleWorld,'fixedUpdate','__s',function(f){return function(){WREF=this;return f.apply(this,arguments)}})}
}
function tick(){try{dmgM();clockM();worldM();adM();comps();guard()}catch(e){}}
window.__STARRY_TICK=tick;setInterval(tick,1500);tick();
})();
)JS";

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_lfdl_LfdlHooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint speed, jint noad, jint ik) {
    (void) env; (void) cls;
    int d = dmg < 1 ? 1 : (dmg > 1000 ? 1000 : dmg);
    int sp = speed < 1 ? 1 : (speed >5 ? 5 : speed);
    g_dmg.store(d);
    g_inv.store(inv != 0 ? 1 : 0);
    g_speed.store(sp);
    g_noad.store(noad != 0 ? 1 : 0);
    g_ik.store(ik != 0 ? 1 : 0);
    LFDL_LOGI("[Lfdl] state dmg=%d inv=%d speed=%d noad=%d ik=%d",
              d, inv != 0 ? 1 : 0, sp, noad != 0 ? 1 : 0, ik != 0 ? 1 : 0);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_starry_magic_lfdl_LfdlHooks_nativePatchJs(JNIEnv* env, jclass cls) {
    (void) cls;
    return env->NewStringUTF(kPatchJsFmt);
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void) vm; (void) reserved;
    LFDL_LOGI("[Lfdl] hook loaded");
    return JNI_VERSION_1_6;
}
