/* ================================================================
 *  雷霆战机：集结 1.30.5 — 星光玩法层（重写版，2026-11-29）
 *
 *  设计（依据 1.30.5 实测）：
 *   - 菜单/鉴权/公告由 Strap + MenuService 负责，这里只管玩法
 *   - 零 native hook：全部经 CocosJsBridge.evalOnGLThread 做 JS 源码级改写
 *   - 开关落盘 <files>/mod_sw.txt，JS 侧每 200ms 读一次（改完立即生效，不用重启）
 *
 *  四个补丁锚点（1.30.5 明文 jsc，命中数必须恰好 1）：
 *    EnemyMgr.hurtEnemy / BossMgr.hurtBoss → 伤害参数 ×100
 *    PlaneMgr 受击分支                    → return !1（无敌）
 *    BattleMgr.update                     → 每帧多跑 (倍率-1) 次 updateLogic
 * ================================================================ */
#include "LtzjMod.h"

#include "Includes/Logger.h"

#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <link.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>

static JavaVM* g_vm = nullptr;
static jobject g_app = nullptr;
static jmethodID g_evalMid = nullptr;

static std::atomic_bool g_ready{false};
static std::atomic_bool g_jsInstalled{false};
static std::atomic_bool g_wrote{false};
static std::atomic_bool g_bootStarted{false};

static volatile bool g_dmg = false;
static volatile bool g_inv = false;
static volatile bool g_noad = false;
static volatile int  g_speed = 1;

static char g_switchPath[256] = {0};
static char g_statusPath[256] = {0};
static char g_probePath[256] = {0};
static char g_dumpPath[256] = {0};

static const char* kBridgeJsFmt = R"JS(
(function(){var G=(typeof globalThis!=='undefined')?globalThis:this;if(G.MOD)return;var P='%s',C={},T=0;function R(){try{var s=jsb.fileUtils.getStringFromFile(P);if(s)C=JSON.parse(s);}catch(e){}}function V(){var t=Date.now();if(t-T>200){T=t;R();}return C;}var M={};for(var i=1;i<=15;i++){(function(n){Object.defineProperty(M,'feature'+n,{get:function(){var c=V();return !!(c.f&&c.f.charAt(n-1)==='1');}});})(i);}Object.defineProperty(M,'spd',{get:function(){return V().spd|0;}});G.MOD=M;})();
)JS";

static const char* kPatchJsFmt = R"JS(
(function(){
 if(window.__STARRY_P) return; window.__STARRY_P=1;
 var ST='%s', out=[], t0=Date.now();
 function W(){try{jsb.fileUtils.writeStringToFile(out.join('\n'),ST)}catch(e){}}
 function ccx(){try{return (typeof cc!=='undefined')?cc:(window.cc||null)}catch(e){return null}}
 function cls(n){try{var c=ccx();return (c&&c.js&&c.js.getClassByName)?c.js.getClassByName(n):null}catch(e){return null}}
 function on(i){var M=window.MOD;return !!(M&&M['feature'+i])}
 function entries(){
  try{var S=(typeof System!=='undefined')?System:(window.System||null); if(!S||!S.entries) return null;
      var m=S.entries(), a=[]; if(m&&typeof m.forEach==='function'){m.forEach(function(v,k){a.push([k,v])});return a}
      if(m&&typeof m[Symbol.iterator]==='function'){var it=m[Symbol.iterator](),r;while(!(r=it.next()).done)a.push(r.value);return a}
  }catch(e){} return null}
 function args(name,a){try{window.__SDA=window.__SDA||{};var n=window.__SDA[name]||0;if(n>=4)return;window.__SDA[name]=n+1;var p=[];for(var i=0;i<a.length;i++){var v=a[i];p.push(i+':'+(typeof v)+(typeof v==='number'?('='+v):''))}out.push('ARGS '+name+' ['+p.join(', ')+']');W();}catch(e){}}
 function dmgPatch(key,p,name,idx,onId){try{if(typeof p[name]!=='function'||p[name].__s)return false;var f=p[name];p[name]=function(){var a=arguments;args(name,a);try{if(on(onId))a[idx]=a[idx]*100}catch(e){}return f.apply(this,a)};p[name].__s=1;out.push('PATCH '+key+'.'+name+' idx='+idx);return true}catch(e){return false}}
 function patchDmg(key,C){try{var p=C.prototype;var ms=['hurt','takeDamage'];
  for(var mi=0;mi<ms.length;mi++){var m=ms[mi];if(typeof p[m]!=='function'||p[m].__d)continue;var f=p[m];
   p[m]=function(){var a=arguments;try{if(on(1)&&typeof a[0]==='number'&&a[0]>0){a[0]=a[0]*100}}catch(e){}return f.apply(this,a)};
   p[m].__d=1;out.push('PATCH '+key+'.'+m+'(dmg x100 arg0) name='+(C.name||'?'))}}catch(e){}}
 function patchNs(key,ns){
  try{var ks=Object.keys(ns||{});for(var i=0;i<ks.length;i++){var C=ns[ks[i]];if(typeof C!=='function'||!C.prototype)continue;var p=C.prototype;
   // 伤害倍率已撤（会叠乘/打乱 Boss 阶段），确认稳定后再单独加
   if(typeof p.hurtEnemy==='function'&&!p.hurtEnemy2){p.hurtEnemy2=1}
   // 同上
   if(typeof p.update==='function'&&!p.update.__s&&/BattleMgr/.test(key)){var u=p.update;p.update=function(t){var r=u.call(this,t);try{var M=window.MOD,n=(M&&(M.spd|0))||1;if(on(4)&&!this.isInPreview&&n>1){if(n>10)n=10;for(var j=1;j<n&&this.isInFight();j++)this.updateLogic(t,t)}}catch(e){}return r};p.update.__s=1;out.push('PATCH '+key+'.update')}
  }}catch(e){}}
 function tick(){
  var c=ccx(); if(!c||!c.js) { }
  var es=entries(); if(es){for(var q=0;q<es.length;q++){var k=es[q][0],ns=es[q][1];
    if(!/Enemy|Boss|BattleMgr|PlaneMgr|Reward|Ad|Video|Shop|Pay/i.test(k)) continue;
    if(out.join('|').indexOf('MOD '+k)<0){
      var ks2=Object.keys(ns||{}), meth=[];
      for(var z=0;z<ks2.length;z++){var C2=ns[ks2[z]];if(typeof C2==='function'&&C2.prototype){var pn=Object.getOwnPropertyNames(C2.prototype).filter(function(x){return /hurt|damage|Damage|Hp|hp|dead|Dead|ad$|Ad$|reward|Reward|show|Show/.test(x)});if(pn.length)meth.push(ks2[z]+':'+pn.join(','))}}
      out.push('MOD '+k+' keys='+ks2.slice(0,6).join(',')+' | '+meth.join(' ; '))}
    patchNs(k,ns);}}
  if(!c||!c.js) { W(); return; }
  try{var R=window.jsb&&jsb.reflection; if(R&&typeof R.callStaticMethod==='function'&&!R.callStaticMethod.__s){
    var ocs=R.callStaticMethod;
    R.callStaticMethod=function(cls,m,sig){try{if(on(3)&&/anythink|ATRewardedVideo|RewardedVideo/i.test(''+cls)&&/show|loadAndShow/i.test(''+m)){try{var g0=(typeof globalThis!=='undefined')?globalThis:window;var hit=[],pid0=''+(arguments[3]||'');Object.keys(g0).forEach(function(kk){if(/RewardedVideo/i.test(kk)&&typeof g0[kk]==='function'){try{g0[kk](pid0,'{}');hit.push(kk)}catch(e){}}});out.push('AD fired '+hit.join(',')||'AD fired none');W();}catch(e){} var ds=[];for(var ai=0;ai<arguments.length;ai++)ds.push(ai+':'+(typeof arguments[ai])+(typeof arguments[ai]==='string'?('='+arguments[ai]):''));out.push('AD call '+cls+'.'+m+' sig='+sig+' ['+ds.join(', ')+']');W();return ocs.call(this,'com/starry/magic/cocos/LtzjHooks','fakeRewardShow','(Ljava/lang/String;)V', arguments[3]||'');}}catch(e){}
      return ocs.apply(this,arguments)};
    R.callStaticMethod.__s=1; out.push('PATCH jsb.reflection.callStaticMethod'); W();
  }}catch(e){}
  var names=['EnemyMgr','BossMgr','BattleMgr','PlaneMgr','XPlane'];
  for(var k=0;k<names.length;k++){
   var n=names[k], C=cls(n); if(!C||!C.prototype) continue;
   var p=C.prototype, tag='#'+n;
   if(out.join('|').indexOf(tag)<0){
    var ks=Object.getOwnPropertyNames(p).filter(function(x){try{return typeof p[x]==='function'}catch(e){return false}});
    out.push(tag+' = '+ks.join(','));
   }
   if(n==='EnemyMgr'&&typeof p.hurtEnemy==='function'&&!p.hurtEnemy.__s){var f=p.hurtEnemy;p.hurtEnemy=function(){var a=arguments;try{if(on(1))a[1]=a[1]*100}catch(e){}return f.apply(this,a)};p.hurtEnemy.__s=1;out.push('PATCH EnemyMgr.hurtEnemy')}
   if(n==='BossMgr'&&typeof p.hurtBoss==='function'&&!p.hurtBoss.__s){var g=p.hurtBoss;p.hurtBoss=function(){var a=arguments;try{if(on(1))a[0]=a[0]*100}catch(e){}return g.apply(this,a)};p.hurtBoss.__s=1;out.push('PATCH BossMgr.hurtBoss')}
   if(n==='BattleMgr'&&typeof p.update==='function'&&!p.update.__s){var u=p.update;p.update=function(t){var r=u.call(this,t);try{var M=window.MOD,n=(M&&(M.spd|0))||1;if(on(4)&&!this.isInPreview&&n>1){if(n>10)n=10;for(var i=1;i<n&&this.isInFight();i++)this.updateLogic(t,t)}}catch(e){}return r};p.update.__s=1;out.push('PATCH BattleMgr.update')}
   if(n==='XPlane'&&typeof p.hurt==='function'&&!p.hurt.__s){var h=p.hurt;p.hurt=function(){try{if(on(2))return false}catch(e){}return h.apply(this,arguments)};p.hurt.__s=1;out.push('PATCH XPlane.hurt')}
  }
  W();
 }
 setInterval(tick,1500); tick();
})();
)JS";

static const char* kHealJs = R"JS(
(function(){
"use strict";
var BUILD="LTZJ-heal-57478c5a";
function shout(s){try{if("undefined"!=typeof console&&console.log)console.log("[MOD自愈]"+BUILD+" "+s)}catch(e){}}
function note(s){try{var W="undefined"!=typeof window?window:null;if(W){(W.MOD_HEAL_LOG=W.MOD_HEAL_LOG||[]).push(s)}}catch(e){}shout(s)}
try{
if("undefined"==typeof System||"function"!=typeof System.register){shout("☠ 没有 System.register，不装（游戏照常跑）");return}
try{var W0="undefined"!=typeof window?window:null;if(W0){if(W0.__MOD_HEAL_LTZJ){shout("已装过 "+W0.__MOD_HEAL_LTZJ+"，跳过");return}W0.__MOD_HEAL_LTZJ=BUILD}}catch(e){}
try{if(1!==new Function("return 1")())throw new Error("bad")}catch(e){shout("☠ new Function 不可用，不装（游戏照常跑）");return}
var HAS=Object.prototype.hasOwnProperty;
var PLAN={},WATCH={},SEEN={};
PLAN["chunks:///_virtual/EnemyMgr.ts"]=[{t:"dmg_enemy",f:1,rx:"hurtEnemy\\(([\\w$]+),([\\w$]+),([\\w$]+)\\)\\{if\\(this\\.battleMgr\\.state!==[\\w$]+\\.S_GAME&&this\\.battleMgr\\.state!==[\\w$]+\\.S_ENDLESS_FRIEND\\)return!1;",mk:"_MODq1e",need:[],xneed:[],rep:function(){var m=arguments;return ""+m[0]+"try{var MOD_on=\"undefined\"!=typeof window&&window.MOD&&window.MOD.feature1;var MOD_w=\"undefined\"!=typeof window?window:{};var MOD_k=\"_MODq1e\"+(MOD_on?\"on\":\"off\");MOD_w[MOD_k]=(MOD_w[MOD_k]||0)+1;if(MOD_w[MOD_k]<=5&&\"undefined\"!=typeof console)console.log(\"[MOD]f1 小怪伤害 开关=\"+(MOD_on?1:0)+\" 改前=\"+"+m[2]+"+\" 改后=\"+(MOD_on?"+m[2]+"*100:"+m[2]+"));if(MOD_on)"+m[2]+"="+m[2]+"*100;}catch(MOD_e){}";}}];
PLAN["chunks:///_virtual/BossMgr.ts"]=[{t:"dmg_boss",f:1,rx:"hurtBoss\\(([\\w$]+),([\\w$]+)=!0,([\\w$]+)=!1,([\\w$]+),([\\w$]+)=!0\\)\\{if\\(this\\.battleMgr\\.state!==[\\w$]+\\.S_GAME&&this\\.battleMgr\\.state!==[\\w$]+\\.S_ENDLESS_FRIEND\\)return!1;const ([\\w$]+)=this\\.boss,([\\w$]+)=[\\w$]+\\.instance,([\\w$]+)=\\7\\.towerData;",mk:"_MODq1b",need:["isMultiTowerBattleMode"],xneed:["get isBossImmunityDamage("],rep:function(){var m=arguments;return ""+m[0]+"try{var MOD_on=\"undefined\"!=typeof window&&window.MOD&&window.MOD.feature1;var MOD_w=\"undefined\"!=typeof window?window:{};var MOD_k=\"_MODq1b\"+(MOD_on?\"on\":\"off\");MOD_w[MOD_k]=(MOD_w[MOD_k]||0)+1;var MOD_g=!!("+m[7]+".isBossImmunityDamage||"+m[7]+".isMultiTowerBattleMode);if(MOD_w[MOD_k]<=5&&\"undefined\"!=typeof console)console.log(\"[MOD]f1 Boss伤害 开关=\"+(MOD_on?1:0)+\" 排名模式放过=\"+(MOD_g?1:0)+\" 改前=\"+"+m[1]+"+\" 改后=\"+(MOD_on&&!MOD_g?"+m[1]+"*100:"+m[1]+"));if(MOD_on&&!MOD_g)"+m[1]+"="+m[1]+"*100;}catch(MOD_e){}";}}];
PLAN["chunks:///_virtual/PlaneMgr.ts"]=[{t:"inv",f:2,rx:"if\\(([\\w$]+)\\)return ([\\w$]+)\\.syncTickAcked\\+\\+,!1;",mk:"_MODq2",need:[],xneed:[],rep:function(){var m=arguments;return ""+m[0]+"try{var MOD_on=\"undefined\"!=typeof window&&window.MOD&&window.MOD.feature2;var MOD_w=\"undefined\"!=typeof window?window:{};var MOD_k=\"_MODq2\"+(MOD_on?\"on\":\"off\");MOD_w[MOD_k]=(MOD_w[MOD_k]||0)+1;if(MOD_w[MOD_k]<=5&&\"undefined\"!=typeof console)console.log(\"[MOD]f2 无敌 开关=\"+(MOD_on?1:0)+\" 拦截=\"+(MOD_on?1:0));if(MOD_on)return!1;}catch(MOD_e){}";}}];
PLAN["chunks:///_virtual/BattleMgr.ts"]=[{t:"spd",f:3,rx:"update\\(([\\w$]+)\\)\\{([\\w$]+)\\.tickMirrors\\(\\1\\),this\\.logicUpdater\\.doUpdate\\(\\1\\)\\}",mk:"_MODq3",need:["isInFight(","updateLogic(","isInPreview","logicUpdater.frameInterval"],xneed:[],rep:function(){var m=arguments;return "update("+m[1]+"){"+m[2]+".tickMirrors("+m[1]+"),this.logicUpdater.doUpdate("+m[1]+");var MOD_n=1;try{var MOD_on=\"undefined\"!=typeof window&&window.MOD&&window.MOD.feature4;var MOD_w=\"undefined\"!=typeof window?window:{};var MOD_k=\"_MODq3\"+(MOD_on?\"on\":\"off\");MOD_w[MOD_k]=(MOD_w[MOD_k]||0)+1;if(MOD_w[MOD_k]<=5&&\"undefined\"!=typeof console)console.log(\"[MOD]f3 战速 开关=\"+(MOD_on?1:0)+\" 战斗中=\"+(this.isInFight()?1:0)+\" 预览=\"+(this.isInPreview?1:0));if(MOD_on&&!this.isInPreview){MOD_n=(window.MOD.spd|0)||1;if(MOD_n>10)MOD_n=10;if(MOD_n<1)MOD_n=1;}}catch(MOD_e){}if(MOD_n>1){var MOD_fi=this.logicUpdater.frameInterval,MOD_x=0;for(var MOD_i=1;MOD_i<MOD_n&&this.isInFight();MOD_i++){this.updateLogic(MOD_fi,MOD_fi);MOD_x++}if(MOD_x>0)try{var MOD_w2=\"undefined\"!=typeof window?window:{};MOD_w2._MODq3x=(MOD_w2._MODq3x||0)+1;if(MOD_w2._MODq3x<=5&&\"undefined\"!=typeof console)console.log(\"[MOD]f3 战速 生效 额外逻辑步=\"+MOD_x+\" 目标倍率=\"+MOD_n)}catch(MOD_e2){}}}";}}];
WATCH["chunks:///_virtual/BattleData.ts"]=["get isBossImmunityDamage("];
var NEED=4,DONE=0,REPORTED=false;
var orig=System.register;
System.register=function(name,deps,declare){
var args=Array.prototype.slice.call(arguments);
try{
if("string"==typeof name&&"function"==typeof args[2]){
if(HAS.call(WATCH,name)){var ws=args[2].toString(),wl=WATCH[name],wi;for(wi=0;wi<wl.length;wi++)if(ws.indexOf(wl[wi])>=0)SEEN[wl[wi]]=1}
if(HAS.call(PLAN,name)){
var jobs=PLAN[name],src=args[2].toString(),out=src,k,idem=0,fresh=0;
for(k=0;k<jobs.length;k++){var j=jobs[k];
if(out.indexOf(j.mk)>=0){note("☆ f"+j.f+" "+j.t+" 已有标记，幂等跳过");idem++;continue}
var lack=null,q;
for(q=0;q<j.need.length;q++)if(out.indexOf(j.need[q])<0){lack=j.need[q];break}
if(null===lack)for(q=0;q<j.xneed.length;q++)if(1!==SEEN[j.xneed[q]]){lack=j.xneed[q]+"（别的模块里）";break}
if(null!==lack){note("☠ f"+j.f+" "+j.t+" 依赖的 "+lack+" 找不到，拒装这一处");continue}
var g=new RegExp(j.rx,"g"),n=0,mm;
while((mm=g.exec(out))!==null){n++;if(mm.index===g.lastIndex)g.lastIndex++;if(n>1)break}
if(1!==n){note("☠ f"+j.f+" "+j.t+" 锚点命中 "+n+" 次（要求1），拒装这一处");continue}
var before=out;
out=out.replace(new RegExp(j.rx),j.rep);
if(out===before){note("☠ f"+j.f+" "+j.t+" 替换后文本没变，拒装");continue}
if(out.indexOf(j.mk)<0){out=before;note("☠ f"+j.f+" "+j.t+" 替换后找不到标记，已回退");continue}
fresh++;note("✔ f"+j.f+" "+j.t+" 已打补丁（待重建）")
}
if(out!==src){
var rb=new Function("return ("+out+")")();
if("function"!=typeof rb){note("☠ "+name+" 重建结果不是函数，整模块回退");DONE+=idem}
else if(rb.length!==args[2].length){note("☠ "+name+" 重建后形参 "+rb.length+"!="+args[2].length+"，整模块回退");DONE+=idem}
else{args[2]=rb;DONE+=idem+fresh;note("✅ "+name+" 已自愈")}
}else{DONE+=idem}
if(DONE>=NEED&&!REPORTED){REPORTED=true;note("★自愈完成 "+DONE+"/"+NEED)}
}
}
}catch(e){note("☠ "+name+" 自愈抛异常："+e)}
return orig.apply(this,args)
};
function bridge(){try{var W="undefined"!=typeof window?window:null;if(!W)return"无window";if(!W.MOD)return"无(外壳没注入 window.MOD)";var on=[];for(var i=1;i<=3;i++)if(W.MOD["feature"+i])on.push(i);return"有，已开 feature["+on.join(",")+"]"}catch(e){return"读不到("+e+")"}}
try{if("undefined"!=typeof setTimeout)setTimeout(function(){note((DONE>=NEED?"★总结 自愈 ":"☠☠ 自愈只装了 ")+DONE+"/"+NEED+"  MOD桥="+bridge())},8000)}catch(e){}
shout("已挂载，等 "+NEED+" 个补丁")
}catch(e){shout("☠ 自愈块装载失败："+e+"（游戏照常跑）")}
})();
)JS";

/* ---------- 基础工具 ---------- */

static JNIEnv* Env(bool* detach) {
    *detach = false;
    if (!g_vm) return nullptr;
    JNIEnv* env = nullptr;
    int st = g_vm->GetEnv((void**)&env, JNI_VERSION_1_6);
    if (st == JNI_EDETACHED) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != 0) return nullptr;
        *detach = true;
    } else if (st != JNI_OK) {
        return nullptr;
    }
    return env;
}

static bool LibLoaded(const char* name) {
    struct Ctx { const char* name; bool hit; } ctx{name, false};
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        Ctx* c = (Ctx*)data;
        const char* n = info->dlpi_name;
        if (n && strstr(n, c->name)) { c->hit = true; return 1; }
        return 0;
    }, &ctx);
    return ctx.hit;
}

static jclass FindAppClass(JNIEnv* env, const char* name) {
    if (!g_app) return nullptr;
    jclass appCls = env->GetObjectClass(g_app);
    jmethodID getCl = env->GetMethodID(appCls, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject cl = getCl ? env->CallObjectMethod(g_app, getCl) : nullptr;
    env->DeleteLocalRef(appCls);
    if (!cl) { env->ExceptionClear(); return nullptr; }
    jclass clCls = env->GetObjectClass(cl);
    jmethodID loadClass = env->GetMethodID(clCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring jn = env->NewStringUTF(name);
    jobject cls = loadClass ? env->CallObjectMethod(cl, loadClass, jn) : nullptr;
    env->DeleteLocalRef(jn);
    env->DeleteLocalRef(clCls);
    env->DeleteLocalRef(cl);
    if (!cls) { env->ExceptionClear(); return nullptr; }
    return (jclass)cls;
}

static void EvalJs(const char* js) {
    if (!g_vm || !js) return;
    if (!g_evalMid) { LOGW("[Ltzj] EvalJs skipped: evalMid null"); return; }
    bool detach = false;
    JNIEnv* env = Env(&detach);
    if (!env) return;
    jclass cls = FindAppClass(env, "com.starry.magic.cocos.CocosJsBridge");
    if (!cls) LOGW("[Ltzj] EvalJs skipped: CocosJsBridge class not found");
    if (cls) {
        jstring jjs = env->NewStringUTF(js);
        env->CallStaticVoidMethod(cls, g_evalMid, jjs);
        env->DeleteLocalRef(jjs);
        env->DeleteLocalRef(cls);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (detach) g_vm->DetachCurrentThread();
}

static void WriteSwitch() {
    if (!g_switchPath[0]) return;
    char f[16];
    for (int i = 0; i < 15; i++) f[i] = '0';
    f[15] = 0;
    if (g_dmg) f[0] = '1';
    if (g_inv) f[1] = '1';
    if (g_noad) f[2] = '1';
    if (g_speed > 1) f[3] = '1';
    char buf[128];
    int n = snprintf(buf, sizeof(buf), "{\"f\":\"%s\",\"spd\":%d,\"js\":%d}", f, g_speed, g_jsInstalled.load() ? 1 : 0);
    FILE* fp = fopen(g_switchPath, "w");
    if (fp) {
        fwrite(buf, 1, (size_t)n, fp);
        fclose(fp);
        g_wrote.store(true);
    }
}

/* 引擎可 eval 的判据：让 JS 写一个探针文件，能写到就说明 evalString 真的执行了 */
static bool ProbeEval() {
    if (!g_probePath[0]) return false;
    unlink(g_probePath);
    char js[384];
    snprintf(js, sizeof(js), "try{jsb.fileUtils.writeStringToFile('1','%s')}catch(e){}", g_probePath);
    EvalJs(js);
    for (int i = 0; i < 15; i++) {
        usleep(20 * 1000);
        if (access(g_probePath, F_OK) == 0) return true;
    }
    return false;
}

static void InstallJs() {
    if (g_jsInstalled.load()) return;
    if (!LibLoaded("libcocos.so")) return;
    if (!ProbeEval()) return;                        // 引擎真的能 eval 才继续
    static char boot[8192];
    snprintf(boot, sizeof(boot), kBridgeJsFmt, g_switchPath);
    EvalJs(boot);                                    // window.MOD 读开关文件
    static char pj[8192];
    snprintf(pj, sizeof(pj), kPatchJsFmt, g_dumpPath);  // 原型补丁 + 类/方法 dump（自调度重试）
    EvalJs(pj);
    g_jsInstalled.store(true);
    LOGI("[Ltzj] bridge+patch JS installed (switch=%s dump=%s)", g_switchPath, g_dumpPath);
}

/* ---------- 对框架暴露的接口 ---------- */

static void EnsureJava() {
    bool detach = false;
    JNIEnv* env = Env(&detach);
    if (env) {
        jclass at = env->FindClass("android/app/ActivityThread");
        if (at) {
            jmethodID cur = env->GetStaticMethodID(at, "currentApplication", "()Landroid/app/Application;");
            if (cur) {
                jobject app = env->CallStaticObjectMethod(at, cur);
                if (app) g_app = env->NewGlobalRef(app);
            }
            env->DeleteLocalRef(at);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (g_app) {
            jclass ctxCls = env->GetObjectClass(g_app);
            jmethodID getFiles = env->GetMethodID(ctxCls, "getFilesDir", "()Ljava/io/File;");
            jobject files = getFiles ? env->CallObjectMethod(g_app, getFiles) : nullptr;
            env->DeleteLocalRef(ctxCls);
            if (files) {
                jclass fCls = env->GetObjectClass(files);
                jmethodID getPath = env->GetMethodID(fCls, "getAbsolutePath", "()Ljava/lang/String;");
                jstring jp = getPath ? (jstring)env->CallObjectMethod(files, getPath) : nullptr;
                if (jp) {
                    const char* p = env->GetStringUTFChars(jp, nullptr);
                    if (p) {
                        snprintf(g_switchPath, sizeof(g_switchPath), "%s/mod_sw.txt", p);
                        snprintf(g_statusPath, sizeof(g_statusPath), "%s/js_status.txt", p);
                        snprintf(g_probePath, sizeof(g_probePath), "%s/eval_probe.txt", p);
                        snprintf(g_dumpPath, sizeof(g_dumpPath), "%s/js_dump.txt", p);
                        env->ReleaseStringUTFChars(jp, p);
                    }
                    env->DeleteLocalRef(jp);
                }
                env->DeleteLocalRef(fCls);
                env->DeleteLocalRef(files);
            }
            jclass bridge = FindAppClass(env, "com.starry.magic.cocos.CocosJsBridge");
            if (bridge) {
                g_evalMid = env->GetStaticMethodID(bridge, "evalOnGLThread", "(Ljava/lang/String;)V");
                env->DeleteLocalRef(bridge);
            }
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (detach) g_vm->DetachCurrentThread();
    }
}

bool Ltzj_TryInit(JavaVM* jvm) {
    g_vm = jvm;
    EnsureJava();
    g_ready.store(true);
    WriteSwitch();
    InstallJs();
    LOGI("[Ltzj] init ok switch=%s eval=%d", g_switchPath, g_evalMid ? 1 : 0);
    return true;
}

/* JNI_OnLoad 阶段就起线程等 libcocos：抢在游戏注册 System 模块之前把 heal 块挂上 */
static void* JsBootThread(void*) {
    for (int i = 0; i < 24000; i++) {           // 最多等 120s（有些冷启隐私页停留较久）
        if (LibLoaded("libcocos.so")) {
            if (!g_evalMid) EnsureJava();
            if (ProbeEval()) {
                LOGI("[Ltzj] engine ready at iter=%d, installing JS", i);
                InstallJs();
                if (g_jsInstalled.load()) return nullptr;
            }
        }
        if ((i % 2000) == 0) LOGI("[Ltzj] waiting libcocos iter=%d", i);
        usleep(5 * 1000);
    }
    LOGW("[Ltzj] libcocos wait timeout");
    return nullptr;
}

void Ltzj_OnLoad(JavaVM* jvm) {
    g_vm = jvm;
    pthread_t th;
    if (pthread_create(&th, nullptr, JsBootThread, nullptr) == 0) pthread_detach(th);
}

bool Ltzj_IsReady() { return g_ready.load(); }

void Ltzj_Tick(const bool* features, const int* values) {
    if (!features) return;
    bool dmg = features[LTZJ_FEAT_DMG100];
    bool inv = features[LTZJ_FEAT_INVINCIBLE];
    int  spd = values ? values[LTZJ_FEAT_SPEED] : 1;
    if (spd < 1) spd = 1;
    if (spd > 10) spd = 10;
    bool changed = (dmg != g_dmg) || (inv != g_inv) || (spd != g_speed);
    g_dmg = dmg;
    g_inv = inv;
    g_speed = spd;
    if (changed) WriteSwitch();
    InstallJs();
}

static void* JsBootThread(void*);

void Ltzj_OnFeatureChanged(int featNum, bool enabled) {
    // 菜单一开就会回调这里：在这里起 JS 注入线程（不依赖 tryInit/授权状态）
    if (!g_bootStarted.exchange(true)) {
        EnsureJava();
        pthread_t th;
        if (pthread_create(&th, nullptr, JsBootThread, nullptr) == 0) pthread_detach(th);
    }
    if (featNum == LTZJ_FEAT_DMG100) g_dmg = enabled;
    if (featNum == LTZJ_FEAT_INVINCIBLE) g_inv = enabled;
    if (featNum == LTZJ_FEAT_NO_AD) g_noad = enabled;
    WriteSwitch();
    InstallJs();
    LOGI("[Ltzj] feat#%d=%d dmg=%d inv=%d noad=%d spd=%d",
         featNum, enabled ? 1 : 0, g_dmg ? 1 : 0, g_inv ? 1 : 0, g_noad ? 1 : 0, g_speed);
}

void Ltzj_OnValueChanged(int featNum, int value) {
    if (featNum == LTZJ_FEAT_SPEED) {
        if (value < 1) value = 1;
        if (value > 10) value = 10;
        g_speed = value;
        WriteSwitch();
        LOGI("[Ltzj] speed=%d", g_speed);
    }
}

void Ltzj_ForceClear() {
    g_dmg = false;
    g_inv = false;
    g_noad = false;
    g_speed = 1;
    WriteSwitch();
}
