/* ================================================================
 *  雷霆战机：集结 1.30.5 — 星光玩法层（静态分析重写，2026-11-29）
 *
 *  菜单/鉴权/公告由 Strap + MenuService 负责，这里只管玩法。
 *  零 native hook：全部经 CocosJsBridge.evalOnGLThread 注入 JS，运行时改原型。
 *
 *  ★ 1.30.5 战斗核心静态结论（assets/assets/main/index.a4fb4.jsc 解密后逐模块核对）
 *    1) 伤害唯一分发口：
 *         WeaponBulletMgr.weaponBulletHit(target,dmg,bullet) → hurtFunc(target,dmg,bullet)
 *         → EnemyMgr.hurtEnemy(enemy,dmg,bullet) → enemy.hurt(dmg,bullet)
 *         → BossMgr.hurtBossWrapper(dmg) → BossMgr.hurtBoss(dmg) → boss.hurt(dmg,…)
 *       小怪/Boss 的 hp 结算都在 hurt(arg0) 里完成，arg0 就是本次伤害。
 *    2) EnemyMgr / BossMgr / PlatformMgrBase / BattleMgr 都是**普通类**
 *       （模块内 e("EnemyMgr",v) 导出），不是 ccclass；
 *       只有 EnemyPlane / Boss / XPlane 带 @ccclass("同名")。
 *       ⇒ 旧实现用 cc.js.getClassByName('EnemyMgr'|'BossMgr') 恒为 null，
 *         这才是"伤害×100 不生效"的根因（与实参是否为 0 无关）。
 *    3) 取类的可靠通道：System.entries() 遍历已执行模块 → namespace.EnemyMgr 等
 *       （战斗速度一直有效，走的就是这条；system.bundle 无 System.get）。
 *    4) 免广告：游戏自带"看广告"总闸 = PlatformMgrBase.rewardedVideoAd(adName,ok,fail)
 *         if (PrivilegeCardMgr.instance.skipAD) return void(ok && ok());
 *         else platform.doRewardedVideoAd(...)
 *       全部 8 个业务入口（复活/体力/扫荡/结算双倍/商店免费/宝箱/挂机）都只调它。
 *       ⇒ 开关开时直接走游戏自己的 skipAD 分支（调 ok()），不伪造回调、不碰 Native。
 *
 *  开关落盘 <files>/mod_sw.txt：{"f":"<15位>","spd":N,"js":1}
 *    f[0]=伤害 f[1]=无敌 f[2]=免广告 f[3]=战速(开)
 *  JS 侧 window.MOD 每 200ms 重读；补丁脚本自身幂等（window.__STARRY_L），
 *  native 每 4s 重放一次，JS 上下文被重建后能自动重装。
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

/* 玩法补丁：全部走 System.entries() → 模块 namespace → 类原型。
 * %s = <files>/js_dump.txt（诊断落盘，命中前 3 次伤害、ad 跳过、补丁清单） */
static const char* kPatchJsFmt = R"JS(
(function(){
if(window.__STARRY_L)return;window.__STARRY_L=1;
var P='%s',B=[],N={wh:0,he:0,pos:0,sum:0,ph:0,ps:0,die:0,a:0,g:0},DONE={};
function W(){try{jsb.fileUtils.writeStringToFile(B.join('\n'),P)}catch(e){}}
function L(s){if(B.length<800){B.push(s);W()}}
function on(i){try{var M=window.MOD;return !!(M&&M['feature'+i])}catch(e){return !1}}
function mods(){try{var S=(typeof System!=='undefined'&&System)?System:window.System;if(!S||!S.entries)return null;return S.entries()}catch(e){return null}}
function each(fn){var it=mods();if(!it)return;try{if(typeof it.forEach==='function'){it.forEach(function(v,k){fn(k,v)});return}var r=it[Symbol.iterator](),x;while(!(x=r.next()).done)fn(x.value[0],x.value[1])}catch(e){}}
function find(n){var h=null;each(function(k,v){if(k===n)h=v});return h}
function has(C,m,mk){try{return !!(C&&C.prototype&&C.prototype[m]&&C.prototype[m][mk])}catch(e){return !1}}
function wrap(C,m,mk,f){try{var p=C&&C.prototype;if(!p)return !1;var o=p[m];if(typeof o!=='function'||o[mk])return !1;var w=f(o);w[mk]=1;p[m]=w;return !0}catch(e){return !1}}
function attack(){var m=find('chunks:///_virtual/XPlane.ts');if(!m||!m.XPlane)return;if(DONE.g&&has(m.XPlane,'getAttack','__sa'))return;
if(wrap(m.XPlane,'getAttack','__sa',function(f){return function(t){var v=f.call(this,t);try{if(on(1)&&typeof v==='number'&&v>0){if(N.g<3){N.g++;L('ATK '+v+'->'+(v*100))}window.__SRC_MUL=2;return v*100}}catch(e){}return v}})){DONE.g=1;L('PATCH XPlane.getAttack')}}
function hit(){var m=find('chunks:///_virtual/WeaponBulletMgr.ts');if(!m||!m.WeaponBulletMgr)return;if(DONE.h&&has(m.WeaponBulletMgr,'weaponBulletHit','__sb'))return;
if(wrap(m.WeaponBulletMgr,'weaponBulletHit','__sb',function(f){return function(){N.wh++;return f.apply(this,arguments)}})){DONE.h=1;L('PATCH WeaponBulletMgr.weaponBulletHit')}}
function dmg(){var m=find('chunks:///_virtual/EnemyMgr.ts');if(!m||!m.EnemyMgr)return;if(DONE.e&&has(m.EnemyMgr,'hurtEnemy','__s'))return;
if(wrap(m.EnemyMgr,'hurtEnemy','__s',function(f){return function(en,d,b){N.he++;try{if(typeof d==='number'){N.sum+=d;if(d>0)N.pos++}}catch(x){}
try{if(!window.__SRC_MUL&&on(1)&&typeof d==='number'&&d>0){d=d*100}}catch(x){}
return f.call(this,en,d,b)}})){DONE.e=1;L('PATCH EnemyMgr.hurtEnemy')}}
function plane(){var m=find('chunks:///_virtual/EnemyPlane.ts');if(!m||!m.EnemyPlane)return;if(DONE.p&&has(m.EnemyPlane,'hurt','__sp'))return;
if(wrap(m.EnemyPlane,'hurt','__sp',function(f){return function(d){var a=arguments;N.ph++;try{if(typeof a[0]==='number'){N.ps+=a[0]}}catch(x){}
try{if(!window.__SRC_MUL&&on(1)&&typeof a[0]==='number'&&a[0]>0){a[0]=a[0]*100}}catch(x){}
return f.apply(this,a)}})){DONE.p=1;L('PATCH EnemyPlane.hurt')}}
function die(){var m=find('chunks:///_virtual/EnemyPlane.ts');if(!m||!m.EnemyPlane)return;if(DONE.dd&&has(m.EnemyPlane,'die','__sd'))return;
if(wrap(m.EnemyPlane,'die','__sd',function(f){return function(){N.die++;try{if(N.die<6)L('DIE hp='+(this&&this.hp))}catch(x){}return f.apply(this,arguments)}})){DONE.dd=1;L('PATCH EnemyPlane.die')}}
function ad(){var m=find('chunks:///_virtual/PlatformMgrBase.ts');if(!m||!m.PlatformMgrBase)return;if(DONE.a&&has(m.PlatformMgrBase,'rewardedVideoAd','__s'))return;
if(wrap(m.PlatformMgrBase,'rewardedVideoAd','__s',function(f){return function(x,y,z){if(on(3)){try{y&&y()}catch(e){}return}return f.apply(this,arguments)}})){DONE.a=1;L('PATCH PlatformMgrBase.rewardedVideoAd')}}
function inv(){var m=find('chunks:///_virtual/XPlane.ts');if(!m||!m.XPlane)return;if(DONE.i&&has(m.XPlane,'hurt','__s'))return;
if(wrap(m.XPlane,'hurt','__s',function(f){return function(){if(on(2))return !1;return f.apply(this,arguments)}})){DONE.i=1;L('PATCH XPlane.hurt')}}
function spd(){var m=find('chunks:///_virtual/BattleMgr.ts');if(!m||!m.BattleMgr)return;if(DONE.s&&has(m.BattleMgr,'update','__s'))return;
if(wrap(m.BattleMgr,'update','__s',function(f){return function(t){var r=f.call(this,t);try{var M=window.MOD,n=(M&&(M.spd|0))||1;if(on(4)&&!this.isInPreview&&n>1){if(n>10)n=10;for(var i=1;i<n&&this.isInFight();i++)this.updateLogic(t,t)}}catch(e){}return r}})){DONE.s=1;L('PATCH BattleMgr.update')}}
function hb(){try{var m=find('chunks:///_virtual/BattleMgr.ts');var bm=m&&m.BattleMgr&&m.BattleMgr._instance;
L('HB wh='+N.wh+' he='+N.he+' pos='+N.pos+' sum='+Math.round(N.sum)+' ph='+N.ph+' psum='+Math.round(N.ps)+' die='+N.die+' mode='+(bm?bm.battleMode:'-')+' st='+(bm?bm.state:'-')+' on='+(on(1)?1:0))}catch(e){L('HB err '+e)}}
function tick(){try{attack();hit();dmg();plane();die();ad();inv();spd()}catch(e){L('tick err '+e)}if(DONE.h&&DONE.e&&DONE.p&&DONE.a&&DONE.i&&DONE.s&&!window.__STARRY_ALL){window.__STARRY_ALL=1;L('ALL PATCHED')}}
window.__STARRY_TICK=tick;setInterval(tick,1500);tick();setInterval(hb,5000);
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

static char g_bootJs[8192] = {0};
static char g_patchJs[8192] = {0};

static void BuildJsOnce() {
    if (!g_bootJs[0])  snprintf(g_bootJs, sizeof(g_bootJs), kBridgeJsFmt, g_switchPath);
    if (!g_patchJs[0]) snprintf(g_patchJs, sizeof(g_patchJs), kPatchJsFmt, g_dumpPath);
}

static void InstallJs() {
    if (g_jsInstalled.load()) return;
    if (!LibLoaded("libcocos.so")) return;
    if (!ProbeEval()) return;                        // 引擎真的能 eval 才继续
    BuildJsOnce();
    EvalJs(g_bootJs);                                // window.MOD 读开关文件
    EvalJs(g_patchJs);                               // 类原型补丁（JS 内每 1.5s 重试）
    g_jsInstalled.store(true);
    LOGI("[Ltzj] bridge+patch JS installed (switch=%s dump=%s)", g_switchPath, g_dumpPath);
}

/* 每 4s 重放一次：补丁脚本自带 window.__STARRY_L 幂等守卫，
 * 游戏 restart / JS 上下文重建后 window 清空 → 自动重装，不必重启进程 */
static void ReplayJs() {
    if (!g_jsInstalled.load() || !g_patchJs[0]) return;
    EvalJs(g_bootJs);
    EvalJs(g_patchJs);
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
    bool dmg  = features[LTZJ_FEAT_DMG100];
    bool inv  = features[LTZJ_FEAT_INVINCIBLE];
    bool noad = features[LTZJ_FEAT_NO_AD];   // 开一次即持久：冷启后菜单状态由框架回灌到 g_features
    int  spd = values ? values[LTZJ_FEAT_SPEED] : 1;
    if (spd < 1) spd = 1;
    if (spd > 10) spd = 10;
    bool changed = (dmg != g_dmg) || (inv != g_inv) || (noad != g_noad) || (spd != g_speed);
    g_dmg = dmg;
    g_inv = inv;
    g_noad = noad;
    g_speed = spd;
    if (changed) WriteSwitch();
    InstallJs();
    static unsigned long long lastReplay = 0;
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        unsigned long long now = (unsigned long long)ts.tv_sec * 1000ULL + (unsigned long long)(ts.tv_nsec / 1000000);
        if (now - lastReplay >= 4000ULL) { lastReplay = now; ReplayJs(); }
    }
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
