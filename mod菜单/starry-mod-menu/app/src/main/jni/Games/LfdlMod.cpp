/* ================================================================
 *  流放地牢 1.0 (com.lfdl.tap) — 星光玩法层
 *
 *  零 native hook：CocosJsBridge.evalOnGLThread 注 JS，运行时改原型。
 *  挂点 100% 取自斌哥 wb-lfdl-v4（不新增、不改语义），只把开关通道
 *  从斌哥的 wb_cmd.txt 文件桥换成框架的 mod_sw.txt。
 *
 *  1) DamageApplicationSystem.applyResolution(world,evt,atk,def,res)
 *       无敌：res 伤害字段清零（outcome 保持 applied）
 *       倍率：finalDamage×N、healthDamage=min(def.hp,hp×N)、applied/overkill/吸血同步
 *  2) DeathSystem.update(frame)  → 收集 hp<=0 前把玩家回满（无敌兜底）
 *  3) FixedStepClock.advance(dt,cb) → dt×2（战斗加速）
 *  4) SideScrollBattleWorld.fixedUpdate(frame) → 缓存 world 实例
 *  5) CombatComponents: BattleHealthComponent(currentHealth/maxHealth/currentShield/dead)
 *                       BattleActorComponent.team('player'|'enemy')
 *
 *  开关落盘 <files>/mod_sw.txt：{"f":"<15位>","dmg":N,"spd":N}
 *    f[1]=无敌 f[3]=战斗加速；dmg=1..100
 * ================================================================ */
#include "LfdlMod.h"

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
static std::atomic_bool g_bootStarted{false};

static volatile int  g_dmgMul = 1;
static volatile bool g_inv = false;
static volatile bool g_noad = false;
static volatile int  g_spd = 1;

static char g_switchPath[256] = {0};
static char g_readyPath[256] = {0};

static const char* kBridgeJsFmt = R"JS(
(function(){var G=(typeof globalThis!=='undefined')?globalThis:this;if(G.MOD)return;var P='%s',C={},T=0;function R(){try{var s=jsb.fileUtils.getStringFromFile(P);if(s)C=JSON.parse(s);}catch(e){}}function V(){var t=Date.now();if(t-T>200){T=t;R();}return C;}var M={};for(var i=1;i<=15;i++){(function(n){Object.defineProperty(M,'feature'+n,{get:function(){var c=V();return !!(c.f&&c.f.charAt(n-1)==='1');}});})(i);}Object.defineProperty(M,'spd',{get:function(){return V().spd|0;}});Object.defineProperty(M,'dmg',{get:function(){return V().dmg|0;}});G.MOD=M;})();
)JS";

static const char* kPatchJsFmt = R"JS(
(function(){
if(window.__STARRY_L)return;window.__STARRY_L=1;
function on(i){try{var M=window.MOD;return !!(M&&M['feature'+i])}catch(e){return false}}
function mul(){try{var v=(window.MOD&&window.MOD.dmg)|0;return v>100?100:(v<1?1:v)}catch(e){return 1}}
function spd(){try{var v=(window.MOD&&window.MOD.spd)|0;return v>5?5:(v<1?1:v)}catch(e){return 1}}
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
else if(n>1&&s.aP){var hp=(typeof res.healthDamage==='number'&&isFinite(res.healthDamage))?res.healthDamage:0,nf=(typeof res.finalDamage==='number'&&isFinite(res.finalDamage))?res.finalDamage:0;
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
    if (!g_evalMid) { LOGW("[Lfdl] EvalJs skipped: evalMid null"); return; }
    bool detach = false;
    JNIEnv* env = Env(&detach);
    if (!env) return;
    jclass cls = FindAppClass(env, "com.starry.magic.cocos.CocosJsBridge");
    if (!cls) LOGW("[Lfdl] EvalJs skipped: CocosJsBridge not found");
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
    if (g_inv) f[0] = '1';          // feat1 -> f[0]
    if (g_noad) f[3] = '1';         // feat4 -> f[3]
    if (g_spd > 1) f[2] = '1';      // feat3 -> f[2]
    char buf[128];
    int n = snprintf(buf, sizeof(buf), "{\"f\":\"%s\",\"dmg\":%d,\"spd\":%d}", f, g_dmgMul, g_spd);
    FILE* fp = fopen(g_switchPath, "w");
    if (fp) { fwrite(buf, 1, (size_t)n, fp); fclose(fp); }
}

static bool EngineReady() {
    if (!g_readyPath[0]) return false;
    unlink(g_readyPath);
    char js[256];
    snprintf(js, sizeof(js), "try{jsb.fileUtils.writeStringToFile('1','%s')}catch(e){}", g_readyPath);
    EvalJs(js);
    for (int i = 0; i < 15; i++) {
        usleep(20 * 1000);
        if (access(g_readyPath, F_OK) == 0) { unlink(g_readyPath); return true; }
    }
    return false;
}

static char g_bootJs[8192] = {0};
static char g_patchJs[32768] = {0};

static void BuildJsOnce() {
    if (!g_bootJs[0])  snprintf(g_bootJs, sizeof(g_bootJs), kBridgeJsFmt, g_switchPath);
    if (!g_patchJs[0]) snprintf(g_patchJs, sizeof(g_patchJs), "%s", kPatchJsFmt);
}

static void InstallJs() {
    if (g_jsInstalled.load()) return;
    if (!LibLoaded("libcocos.so")) { return; }
    if (!EngineReady()) { return; }
    BuildJsOnce();
    EvalJs(g_bootJs);
    EvalJs(g_patchJs);
    g_jsInstalled.store(true);
    LOGI("[Lfdl] patch installed (switch=%s)", g_switchPath);
}

static void ReplayJs() {
    if (!g_jsInstalled.load() || !g_patchJs[0]) return;
    EvalJs(g_bootJs);
    EvalJs(g_patchJs);
}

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
                        snprintf(g_readyPath, sizeof(g_readyPath), "%s/.starry_ready", p);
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

static void* JsBootThread(void*);

bool Lfdl_TryInit(JavaVM* jvm) {
    g_vm = jvm;
    EnsureJava();
    g_ready.store(true);
    WriteSwitch();
    InstallJs();
    LOGI("[Lfdl] init ok switch=%s eval=%d", g_switchPath, g_evalMid ? 1 : 0);
    return true;
}

static void* JsBootThread(void*) {
    for (int i = 0; i < 24000; i++) {
        if (LibLoaded("libcocos.so")) {
            if (!g_evalMid) EnsureJava();
            if (EngineReady()) {
                LOGI("[Lfdl] engine ready at iter=%d", i);
                InstallJs();
                if (g_jsInstalled.load()) return nullptr;
            }
        }
        if ((i % 2000) == 0) LOGI("[Lfdl] waiting libcocos iter=%d", i);
        usleep(5 * 1000);
    }
    LOGW("[Lfdl] libcocos wait timeout");
    return nullptr;
}

void Lfdl_OnLoad(JavaVM* jvm) {
    g_vm = jvm;
    EnsureJava();
    pthread_t th;
    if (pthread_create(&th, nullptr, JsBootThread, nullptr) == 0) pthread_detach(th);
}

bool Lfdl_IsReady() { return g_ready.load(); }

void Lfdl_Tick(const bool* features, const int* values) {
    if (!features) return;
    int dmul = values ? values[LFDL_FEAT_DMG] : 1;
    if (dmul < 1) dmul = 1;
    if (dmul > 100) dmul = 100;
    bool inv = features[LFDL_FEAT_INV];
    bool noad = features[LFDL_FEAT_NOAD];
    int spd = values ? values[LFDL_FEAT_SPD] : 1;
    if (spd < 1) spd = 1;
    if (spd > 5) spd = 5;
    bool changed = (dmul != g_dmgMul) || (inv != g_inv) || (spd != g_spd) || (noad != g_noad);
    g_dmgMul = dmul; g_inv = inv; g_spd = spd; g_noad = noad;
    if (changed) WriteSwitch();
    InstallJs();
    static unsigned long long lastReplay = 0;
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        unsigned long long now = (unsigned long long)ts.tv_sec * 1000ULL + (unsigned long long)(ts.tv_nsec / 1000000);
        if (now - lastReplay >= 4000ULL) { lastReplay = now; ReplayJs(); }
    }
}

void Lfdl_OnFeatureChanged(int featNum, bool enabled) {
    if (!g_bootStarted.exchange(true)) {
        EnsureJava();
        pthread_t th;
        if (pthread_create(&th, nullptr, JsBootThread, nullptr) == 0) pthread_detach(th);
    }
    if (featNum == LFDL_FEAT_INV) g_inv = enabled;
    if (featNum == LFDL_FEAT_NOAD) g_noad = enabled;
    WriteSwitch();
    InstallJs();
    LOGI("[Lfdl] feat#%d=%d dmg=%d inv=%d spd=%d noad=%d", featNum, enabled ? 1 : 0, g_dmgMul, g_inv ? 1 : 0, g_spd, g_noad ? 1 : 0);
}

void Lfdl_OnValueChanged(int featNum, int value) {
    if (featNum == LFDL_FEAT_SPD) {
        if (value < 1) value = 1;
        if (value > 5) value = 5;
        g_spd = value;
        WriteSwitch();
        LOGI("[Lfdl] spd=%d", g_spd);
        return;
    }
    if (featNum == LFDL_FEAT_DMG) {
        if (value < 1) value = 1;
        if (value > 100) value = 100;
        g_dmgMul = value;
        WriteSwitch();
        LOGI("[Lfdl] dmg=%d", g_dmgMul);
    }
}

void Lfdl_ForceClear() {
    g_dmgMul = 1; g_inv = false; g_spd = 1; g_noad = false;
    WriteSwitch();
}
