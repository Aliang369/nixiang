/* ================================================================
 *  雷霆战机：集结 1.30.5 — 星光玩法层（2026-11-29 定稿）
 *
 *  菜单/鉴权/公告由 Strap + MenuService 负责，这里只管玩法。
 *  零 native hook：经 CocosJsBridge.evalOnGLThread 注入 JS，运行时改类原型。
 *
 *  ★ 运行面（实测，勿再按 APK 内的 jsc 推断）
 *    游戏首启会把脚本热更到 /data/user/0/com.a5game.ltzj.jj/files/hot-assets-a/，
 *    实际执行的是 assets/main/index.e67b5.jsc（12,522,224 B / 3874 模块），
 *    APK 内的 assets/assets/main/index.a4fb4.jsc（3736 模块）是旧的一版。
 *    判据：热更版含 bHpLocked / EnemyStateMachine / IHurtable，旧版没有。
 *
 *  ★ 四个挂点
 *    1) 伤害倍率（1..100 滑块）
 *       WeaponBulletMgr.calculateHitDamage(target,bullet,type,base) 是**最终伤害值**：
 *         floor(base × (1+加成) × FinalDamageMultiplier × 易伤 × 减伤)
 *       实测该函数 base 恒为 0（子弹攻击没带进结算），返回值也是 0；
 *       因此倍率挂这里：out>0 → out×N；out==0 → 1000×N（兜底，保证有伤害可放大）。
 *    2) 无敌：XPlane.hurt → 开关开直接 return false
 *    3) 免广告：PlatformMgrBase.rewardedVideoAd(adName,ok,fail)
 *       游戏自带 skipAD 短路（PrivilegeCardMgr.instance.skipAD），
 *       7 个广告入口（复活/体力/扫荡/结算双倍/商店免费/宝箱/挂机）都只调它；
 *       开关开时直接调 ok()，不伪造 TopOn 回调、不碰 Native。
 *    4) 战斗速度 1..10：BattleMgr.update → 每帧多跑 (n-1) 次 updateLogic
 *
 *  ★ 取类方式：System.entries() 遍历已执行模块 → namespace.<类> →
 *    改原型（EnemyMgr/BossMgr/PlatformMgrBase/BattleMgr 都是普通模块类，不是 ccclass，
 *    cc.js.getClassByName 取不到）。补丁每次 tick 校验标记，模块重载会自动重挂。
 *
 *  开关落盘 <files>/mod_sw.txt：{"f":"<15位>","dmg":N,"spd":N,"js":1}
 *    f[0] 保留未用（伤害走 dmg 数值）；f[1]=无敌 f[2]=免广告 f[3]=战速(>1)；dmg=1..100 spd=1..10
 *  JS 侧 window.MOD 每 200ms 重读；脚本幂等（window.__STARRY_L），native 每 4s 重放。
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
static std::atomic_bool g_bootStarted{false};

static volatile int  g_dmgMul = 1;   // 伤害倍率 1..100
static volatile bool g_inv = false;
static volatile bool g_noad = false;
static volatile int  g_speed = 1;

static char g_switchPath[256] = {0};
static char g_readyPath[256] = {0};

static const char* kBridgeJsFmt = R"JS(
(function(){var G=(typeof globalThis!=='undefined')?globalThis:this;if(G.MOD)return;var P='%s',C={},T=0;function R(){try{var s=jsb.fileUtils.getStringFromFile(P);if(s)C=JSON.parse(s);}catch(e){}}function V(){var t=Date.now();if(t-T>200){T=t;R();}return C;}var M={};for(var i=1;i<=15;i++){(function(n){Object.defineProperty(M,'feature'+n,{get:function(){var c=V();return !!(c.f&&c.f.charAt(n-1)==='1');}});})(i);}Object.defineProperty(M,'spd',{get:function(){return V().spd|0;}});Object.defineProperty(M,'dmg',{get:function(){return V().dmg|0;}});G.MOD=M;})();
)JS";

/* 玩法补丁：全部走 System.entries() → 模块 namespace → 类原型（无诊断输出） */
static const char* kPatchJsFmt = R"JS(
(function(){
if(window.__STARRY_L)return;window.__STARRY_L=1;
function on(i){try{var M=window.MOD;return !!(M&&M['feature'+i])}catch(e){return !1}}
function mul(){try{var v=(window.MOD&&window.MOD.dmg)|0;return v>100?100:(v<1?1:v)}catch(e){return 1}}
function mods(){try{var S=(typeof System!=='undefined'&&System)?System:window.System;return (S&&S.entries)?S.entries():null}catch(e){return null}}
function find(n){var it=mods();if(!it)return null;try{if(typeof it.forEach==='function'){var h=null;it.forEach(function(v,k){if(k===n)h=v});return h}var r=it[Symbol.iterator](),x;while(!(x=r.next()).done){if(x.value[0]===n)return x.value[1]}}catch(e){}return null}
function has(C,m,mk){try{return !!(C&&C.prototype&&C.prototype[m]&&C.prototype[m][mk])}catch(e){return !1}}
function wrap(C,m,mk,f){try{var p=C&&C.prototype;if(!p)return;var o=p[m];if(typeof o!=='function'||o[mk])return;var w=f(o);w[mk]=1;p[m]=w;return !0}catch(e){}}
function dmg(){var m=find('chunks:///_virtual/WeaponBulletMgr.ts');if(!m||!m.WeaponBulletMgr)return;if(D.dmg&&has(m.WeaponBulletMgr,'calculateHitDamage','__s'))return;
if(wrap(m.WeaponBulletMgr,'calculateHitDamage','__s',function(f){return function(e,t,i,s){var v=f.apply(this,arguments);var k=mul();
if(k<=1)return v;
return v>0?v*k:1000*k}})){D.dmg=1}}
function ad(){var m=find('chunks:///_virtual/PlatformMgrBase.ts');if(!m||!m.PlatformMgrBase)return;if(D.ad&&has(m.PlatformMgrBase,'rewardedVideoAd','__s'))return;
if(wrap(m.PlatformMgrBase,'rewardedVideoAd','__s',function(f){return function(x,y,z){if(on(3)){try{y&&y()}catch(e){}return}return f.apply(this,arguments)}})){D.ad=1}}
function inv(){var m=find('chunks:///_virtual/XPlane.ts');if(!m||!m.XPlane)return;if(D.inv&&has(m.XPlane,'hurt','__s'))return;
if(wrap(m.XPlane,'hurt','__s',function(f){return function(){if(on(2))return !1;return f.apply(this,arguments)}})){D.inv=1}}
function spd(){var m=find('chunks:///_virtual/BattleMgr.ts');if(!m||!m.BattleMgr)return;if(D.spd&&has(m.BattleMgr,'update','__s'))return;
if(wrap(m.BattleMgr,'update','__s',function(f){return function(t){var r=f.call(this,t);try{var n=(window.MOD&&window.MOD.spd|0)||1;if(on(4)&&!this.isInPreview&&n>1){if(n>10)n=10;for(var i=1;i<n&&this.isInFight();i++)this.updateLogic(t,t)}}catch(e){}return r}})){D.spd=1}}
var D={};
function tick(){try{dmg();ad();inv();spd()}catch(e){}}
window.__STARRY_TICK=tick;setInterval(tick,1500);tick();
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
    if (g_inv) f[1] = '1';
    if (g_noad) f[2] = '1';
    if (g_speed > 1) f[3] = '1';
    char buf[128];
    int n = snprintf(buf, sizeof(buf), "{\"f\":\"%s\",\"dmg\":%d,\"spd\":%d}", f, g_dmgMul, g_speed);
    FILE* fp = fopen(g_switchPath, "w");
    if (fp) {
        fwrite(buf, 1, (size_t)n, fp);
        fclose(fp);
    }
}

/* 引擎 eval 能力握手：让 JS 写一个瞬时文件，读到即删。
 * 这是功能前置条件（不知道引擎能否 eval 就不装补丁），不是诊断探针。 */
static bool EngineReady() {
    if (!g_readyPath[0]) return false;
    unlink(g_readyPath);
    char js[256];
    snprintf(js, sizeof(js), "try{jsb.fileUtils.writeStringToFile('1','%s')}catch(e){}", g_readyPath);
    EvalJs(js);
    for (int i = 0; i < 15; i++) {
        usleep(20 * 1000);
        if (access(g_readyPath, F_OK) == 0) {
            unlink(g_readyPath);
            return true;
        }
    }
    return false;
}

static char g_bootJs[8192] = {0};
static char g_patchJs[8192] = {0};

static void BuildJsOnce() {
    if (!g_bootJs[0])  snprintf(g_bootJs, sizeof(g_bootJs), kBridgeJsFmt, g_switchPath);
    if (!g_patchJs[0]) snprintf(g_patchJs, sizeof(g_patchJs), "%s", kPatchJsFmt);
}

static void InstallJs() {
    if (g_jsInstalled.load()) return;
    if (!LibLoaded("libcocos.so")) return;
    if (!EngineReady()) return;
    BuildJsOnce();
    EvalJs(g_bootJs);
    EvalJs(g_patchJs);
    g_jsInstalled.store(true);
    LOGI("[Ltzj] patch installed (switch=%s)", g_switchPath);
}

/* 每 4s 重放：脚本自带 window.__STARRY_L 幂等守卫，
 * 游戏 restart / JS 上下文重建后自动重装，不必重启进程 */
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
            if (EngineReady()) {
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
    int  dmul = values ? values[LTZJ_FEAT_DMG100] : 1;
    if (dmul < 1) dmul = 1;
    if (dmul > 100) dmul = 100;
    bool inv  = features[LTZJ_FEAT_INVINCIBLE];
    bool noad = features[LTZJ_FEAT_NO_AD];   // 开一次即持久：冷启后菜单状态由框架回灌到 g_features
    int  spd = values ? values[LTZJ_FEAT_SPEED] : 1;
    if (spd < 1) spd = 1;
    if (spd > 10) spd = 10;
    bool changed = (dmul != g_dmgMul) || (inv != g_inv) || (noad != g_noad) || (spd != g_speed);
    g_dmgMul = dmul;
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
    if (featNum == LTZJ_FEAT_INVINCIBLE) g_inv = enabled;
    if (featNum == LTZJ_FEAT_NO_AD) g_noad = enabled;
    WriteSwitch();
    InstallJs();
    LOGI("[Ltzj] feat#%d=%d dmgMul=%d inv=%d noad=%d spd=%d",
         featNum, enabled ? 1 : 0, g_dmgMul, g_inv ? 1 : 0, g_noad ? 1 : 0, g_speed);
}

void Ltzj_OnValueChanged(int featNum, int value) {
    if (featNum == LTZJ_FEAT_DMG100) {
        if (value < 1) value = 1;
        if (value > 100) value = 100;
        g_dmgMul = value;
        WriteSwitch();
        LOGI("[Ltzj] dmgMul=%d", g_dmgMul);
        return;
    }
    if (featNum == LTZJ_FEAT_SPEED) {
        if (value < 1) value = 1;
        if (value > 10) value = 10;
        g_speed = value;
        WriteSwitch();
        LOGI("[Ltzj] speed=%d", g_speed);
    }
}

void Ltzj_ForceClear() {
    g_dmgMul = 1;
    g_inv = false;
    g_noad = false;
    g_speed = 1;
    WriteSwitch();
}
