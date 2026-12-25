#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <pthread.h>
#include <unistd.h>

#include "dobby.h"

#define TCS_LOG "[Tcswjdzz]"
#define TCS_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Tcswjdzz", __VA_ARGS__)
#define TCS_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Tcswjdzz", __VA_ARGS__)

static const char* kLib = "libcocos2djs.so";
static const char* kSeEvalSym = "_ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_";
static const char* kMarker = "__starryTcswjdzzState";
static const char* kSign1 = "getBattleSnakeAtkEnemyMax";
static const char* kSign2 = "t.prototype.playRewardAD";
static const char* kSign3 = "re.TSType.SnakeHurt1";

static JavaVM* g_vm = nullptr;
static std::mutex g_hookMutex;
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_seHooked{false};
static std::atomic<bool> g_spliceDisabled{false};
static std::atomic<int> g_spliceHits{0};
static std::atomic<int> g_damage{1};
static std::atomic<int> g_inv{0};
static std::atomic<int> g_noad{0};
static std::atomic<int> g_speed{1};
static thread_local bool t_inEvalSplice = false;

static jclass g_hooksCls = nullptr;
static jclass g_bridgeCls = nullptr;
static jmethodID g_bridgeEval = nullptr;

static JNIEnv* GetEnv(bool* needDetach) {
    if (!g_vm) return nullptr;
    JNIEnv* env = nullptr;
    jint st = g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (st == JNI_OK) { if (needDetach) *needDetach = false; return env; }
    if (st == JNI_EDETACHED) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
        if (needDetach) *needDetach = true;
        return env;
    }
    return nullptr;
}

static jclass LoadAppClass(JNIEnv* env, const char* name) {
    jclass at = env->FindClass("android/app/ActivityThread");
    if (!at) { env->ExceptionClear(); return nullptr; }
    jmethodID cam = env->GetStaticMethodID(at, "currentApplication", "()Landroid/app/Application;");
    if (!cam) { env->ExceptionClear(); return nullptr; }
    jobject app = env->CallStaticObjectMethod(at, cam);
    if (!app) { env->ExceptionClear(); return nullptr; }
    jclass ctxCls = env->FindClass("android/content/Context");
    if (!ctxCls) { env->ExceptionClear(); return nullptr; }
    jmethodID gcl = env->GetMethodID(ctxCls, "getClassLoader", "()Ljava/lang/ClassLoader;");
    if (!gcl) { env->ExceptionClear(); return nullptr; }
    jobject cl = env->CallObjectMethod(app, gcl);
    if (!cl) { env->ExceptionClear(); return nullptr; }
    jclass clCls = env->FindClass("java/lang/ClassLoader");
    jmethodID loadClass = env->GetMethodID(clCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    if (!loadClass) { env->ExceptionClear(); return nullptr; }
    jstring jn = env->NewStringUTF(name);
    jobject k = env->CallObjectMethod(cl, loadClass, jn);
    env->DeleteLocalRef(jn);
    if (env->ExceptionCheck()) { env->ExceptionClear(); return nullptr; }
    return reinterpret_cast<jclass>(k);
}

static void CacheJava(JNIEnv* env) {
    if (!env) return;
    if (!g_hooksCls) {
        jclass c = LoadAppClass(env, "com.starry.magic.tcswjdzz.TcswjdzzHooks");
        if (c) { g_hooksCls = reinterpret_cast<jclass>(env->NewGlobalRef(c)); env->DeleteLocalRef(c); }
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
    if (!g_bridgeCls) {
        jclass c = LoadAppClass(env, "com.starry.magic.tcswjdzz.TcswjdzzJsBridge");
        if (c) {
            g_bridgeEval = env->GetStaticMethodID(c, "evalOnGLThread", "(Ljava/lang/String;)V");
            if (g_bridgeEval) g_bridgeCls = reinterpret_cast<jclass>(env->NewGlobalRef(c));
            env->DeleteLocalRef(c);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
}

static void EvalJs(const char* js) {
    if (!js || !g_vm) return;
    bool detach = false;
    JNIEnv* env = GetEnv(&detach);
    if (!env) return;
    CacheJava(env);
    if (g_bridgeCls && g_bridgeEval) {
        jstring jjs = env->NewStringUTF(js);
        env->CallStaticVoidMethod(g_bridgeCls, g_bridgeEval, jjs);
        env->DeleteLocalRef(jjs);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (detach) g_vm->DetachCurrentThread();
}

static int clampInt(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static void SyncJsState() {
    int d = clampInt(g_damage.load(), 1, 1000);
    int sp = clampInt(g_speed.load(), 1, 20);
    char js[640];
    snprintf(js, sizeof(js),
             "(function(){try{var g=typeof globalThis!=='undefined'?globalThis:window;"
             "var s=g.__starryTcswjdzzState=g.__starryTcswjdzzState||{};"
             "s.damage=%d;s.inv=%d;s.noAd=%d;s.speed=%d;"
             "}catch(e){}})();",
             d, g_inv.load() ? 1 : 0, g_noad.load() ? 1 : 0, sp);
    EvalJs(js);
}

static bool MemHas(const char* data, size_t size, const char* needle) {
    if (!data || !needle || !*needle) return false;
    return memmem(data, size, needle, strlen(needle)) != nullptr;
}

static bool ReplaceAnchor(std::string& script, const char* anchor, const char* repl, const char* name) {
    size_t pos = script.find(anchor);
    if (pos == std::string::npos) {
        TCS_LOGW(TCS_LOG " anchor missing: %s", name);
        return false;
    }
    if (script.find(anchor, pos + 1) != std::string::npos) {
        TCS_LOGW(TCS_LOG " anchor ambiguous: %s", name);
        return false;
    }
    script.replace(pos, strlen(anchor), repl);
    return true;
}

static bool BuildPatchedScript(const char* src, size_t size, std::string* out) {
    static const char* kPrefix = R"TCS((function(){try{var g=typeof globalThis!=='undefined'?globalThis:window;var s=g.__starryTcswjdzzState=g.__starryTcswjdzzState||{};if(typeof s.damage==='undefined')s.damage=1;if(typeof s.inv==='undefined')s.inv=0;if(typeof s.noAd==='undefined')s.noAd=0;if(typeof s.speed==='undefined')s.speed=1;}catch(e){}})();
)TCS";
    static const char* kDamageA = R"TCS(O = Ft[6];
(function(){try{var st=window.__starryTcswjdzzState;var m=st?(st.damage|0):1;m=m>1000?1000:m;if(m>1&&f.num<0){f.num=Math.floor(f.num*m);f.showNum=Math.floor(Math.abs(f.num));}}catch(e){}})();
var Et = Math.abs(f.num), Bt = Math.min(this.m_curHp, Et);)TCS";
    static const char* kDamageB = R"TCS((function(){try{var st=window.__starryTcswjdzzState;var m=st?(st.damage|0):1;m=m>1000?1000:m;if(m>1&&h.num<0){h.num=Math.floor(h.num*m);h.showNum=Math.floor(Math.abs(h.num));}}catch(e){}})();
var mt = this._changeHp(h.num);
if (h.num < 0) {
E.GData.battleData.bossHurtStartTime)TCS";
    static const char* kInvincible = R"TCS(re.TSMgr.isProbability(this, re.TSType.SnakeHurt1) && (a = 1),(!window.__starryTcswjdzzState||!window.__starryTcswjdzzState.inv)||(a=0);
if (a > 0 && this.m_snakeData.nowHp > 0) {)TCS";
    static const char* kNoAd = R"TCS(t.prototype.playRewardAD = function(t, e, a, o) {
if(window.__starryTcswjdzzState&&window.__starryTcswjdzzState.noAd){e&&e();return}
var n = this;
void 0 === o && (o = !0);
if (o) {)TCS";
    static const char* kMaxTrack = R"TCS(if (f.num < 0) {
Ot = Math.abs(f.num);
var j = N.ArtMgr.getIncreasedEnemyHurtFactor(this.m_uiData.increasedType))TCS";
    static const char* kSetMaxAttack = R"TCS(t.prototype.setSnakeMaxAttack = function(t) {
void 0;
};
t.prototype.setSnakeMinHurt = function(t) {)TCS";
    static const char* kSetBodyMax = R"TCS(t.prototype.setSnakeBodyAtkEnemyMaxHurt = function(t) {
void 0;
};
t.prototype.setSnakeAtkEnemyMaxHurt = function(t, e, i) {)TCS";
    static const char* kSetAtkMax = R"TCS(t.prototype.setSnakeAtkEnemyMaxHurt = function(t, e, i) {
if (!1 && this.snakeAtkEnemyMaxHurt.hurt < t) {
this.snakeAtkEnemyMaxHurt.hurt = t;)TCS";
    static const char* kSetBattleSaem = R"TCS(t.prototype.setBattleSnakeAtkEnemyMax = function(t) {
void 0;
};
t.prototype.getBattleSnakeAtkEnemyMax = function() {)TCS";
    static const char* kReport = R"TCS(t.prototype.report = function(t, e, i, n) {
return !1;
var r = this.createDetail(t, e, i, n), s = this.getReportKey(r);
if (this.m_reportedSet.has(s)) return !1;)TCS";
    static const char* kCheckCheat = R"TCS() && !1 && h.GData.addCheatInvincible(f.BattleMgr.stage);
};
t.prototype.checkCheat2 = function() {)TCS";
    static const char* kCheckCheatG = R"TCS() && !1 && h.GData.addCheatInvincible(g.BattleMgr.stage);
};
t.prototype.checkCheat2 = function() {)TCS";
    static const char* kSuffix = R"TCS(
;(function(){try{var g=typeof globalThis!=='undefined'?globalThis:window;function apply(){try{if(typeof cc==='undefined'||!cc.director)return;if(cc.director.isPaused&&cc.director.isPaused())return;var q=cc.director.getScheduler();if(!q)return;var cur=q.getTimeScale();if(!(cur>0))return;var st=g.__starryTcswjdzzState||{};var m=Number(st.speed)|0;if(!(m>1))m=1;if(m>20)m=20;if(m>1){if(!g.__starryTcswjdzzSpeedOn){g.__starryTcswjdzzBaseSpeed=cur;g.__starryTcswjdzzSpeedOn=1;}else if(cur!==m){g.__starryTcswjdzzBaseSpeed=cur;}if(q.getTimeScale()!==m)q.setTimeScale(m);}else if(g.__starryTcswjdzzSpeedOn){q.setTimeScale(g.__starryTcswjdzzBaseSpeed||1);g.__starryTcswjdzzSpeedOn=0;}}catch(e){}}g.__starryTcswjdzzApplySpeed=apply;apply();if(!g.__starryTcswjdzzSpeedTimer)g.__starryTcswjdzzSpeedTimer=setInterval(apply,100);}catch(e){}})();
)TCS";

    std::string script;
    script.reserve(size + 8192);
    script.append(src, size);
    if (!ReplaceAnchor(script, "O = Ft[6];\nvar Et = Math.abs(f.num), Bt = Math.min(this.m_curHp, Et);", kDamageA, "damageA")) return false;
    if (!ReplaceAnchor(script, "var mt = this._changeHp(h.num);\nif (h.num < 0) {\nE.GData.battleData.bossHurtStartTime", kDamageB, "damageB")) return false;
    if (!ReplaceAnchor(script, "re.TSMgr.isProbability(this, re.TSType.SnakeHurt1) && (a = 1);\nif (a > 0 && this.m_snakeData.nowHp > 0) {", kInvincible, "invincible")) return false;
    if (!ReplaceAnchor(script, "t.prototype.playRewardAD = function(t, e, a, o) {\nvar n = this;\nvoid 0 === o && (o = !0);\nif (o) {", kNoAd, "noAd")) return false;
    if (!ReplaceAnchor(script, "if (f.num < 0) {\n(Ot = Math.abs(f.num)) > x.GData.getBattleSnakeAtkEnemyMax() && x.GData.setBattleSnakeAtkEnemyMax(Ot);\nvar j = N.ArtMgr.getIncreasedEnemyHurtFactor(this.m_uiData.increasedType)", kMaxTrack, "maxTrack")) return false;
    if (!ReplaceAnchor(script, "t.prototype.setSnakeMaxAttack = function(t) {\nthis.snakeMaxAttack = Math.max(this.snakeMaxAttack, t);\n};\nt.prototype.setSnakeMinHurt = function(t) {", kSetMaxAttack, "setSnakeMaxAttack")) return false;
    if (!ReplaceAnchor(script, "t.prototype.setSnakeBodyAtkEnemyMaxHurt = function(t) {\nthis.snakeBodyAtkEnemyMaxHurt = Math.max(t, this.snakeBodyAtkEnemyMaxHurt);\n};\nt.prototype.setSnakeAtkEnemyMaxHurt = function(t, e, i) {", kSetBodyMax, "setSnakeBodyAtkEnemyMaxHurt")) return false;
    if (!ReplaceAnchor(script, "t.prototype.setSnakeAtkEnemyMaxHurt = function(t, e, i) {\nif (this.snakeAtkEnemyMaxHurt.hurt < t) {\nthis.snakeAtkEnemyMaxHurt.hurt = t;", kSetAtkMax, "setSnakeAtkEnemyMaxHurt")) return false;
    if (!ReplaceAnchor(script, "t.prototype.setBattleSnakeAtkEnemyMax = function(t) {\nthis.m_battleData.saem = Math.floor(t);\n};\nt.prototype.getBattleSnakeAtkEnemyMax = function() {", kSetBattleSaem, "setBattleSnakeAtkEnemyMax")) return false;
    if (!ReplaceAnchor(script, "t.prototype.report = function(t, e, i, n) {\nvar r = this.createDetail(t, e, i, n), s = this.getReportKey(r);\nif (this.m_reportedSet.has(s)) return !1;", kReport, "report")) return false;
    static const char* kCheckCheatFAnchor = ") && h.GData.addCheatInvincible(f.BattleMgr.stage);\n};\nt.prototype.checkCheat2 = function() {";
    static const char* kCheckCheatGAnchor = ") && h.GData.addCheatInvincible(g.BattleMgr.stage);\n};\nt.prototype.checkCheat2 = function() {";
    if (script.find(kCheckCheatFAnchor) != std::string::npos) {
        if (!ReplaceAnchor(script, kCheckCheatFAnchor, kCheckCheat, "checkCheat1_f")) return false;
    } else if (script.find(kCheckCheatGAnchor) != std::string::npos) {
        if (!ReplaceAnchor(script, kCheckCheatGAnchor, kCheckCheatG, "checkCheat1_g")) return false;
    } else {
        TCS_LOGW(TCS_LOG " anchor missing: checkCheat1 (f/g)");
        return false;
    }

    script.insert(0, kPrefix);
    script.append(kSuffix);
    out->swap(script);
    return true;
}

typedef bool (*SeEvalString_t)(void* thiz, const char* script, long length, void* ret, const char* fileName);
static SeEvalString_t orig_seEval = nullptr;

static bool hooked_seEval(void* thiz, const char* script, long length, void* ret, const char* fileName) {
    if (!orig_seEval) return false;
    if (!script || t_inEvalSplice || g_spliceDisabled.load()) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    long n = length;
    if (n < 0) n = static_cast<long>(strlen(script));
    if (n < 10 * 1024 * 1024 || n > 48 * 1024 * 1024) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    if (MemHas(script, static_cast<size_t>(n), kMarker)) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    if (!MemHas(script, static_cast<size_t>(n), kSign1) ||
        !MemHas(script, static_cast<size_t>(n), kSign2) ||
        !MemHas(script, static_cast<size_t>(n), kSign3)) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    std::string patched;
    if (!BuildPatchedScript(script, static_cast<size_t>(n), &patched)) {
        g_spliceDisabled.store(true);
        TCS_LOGW(TCS_LOG " splice disabled: anchor set incomplete");
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    int hit = g_spliceHits.fetch_add(1) + 1;
    TCS_LOGI(TCS_LOG " splice #%d len=%ld->%zu file=%s", hit, n, patched.size(), fileName ? fileName : "(null)");
    t_inEvalSplice = true;
    bool ok = orig_seEval(thiz, patched.c_str(), static_cast<long>(patched.size()), ret, fileName);
    t_inEvalSplice = false;
    if (!ok) { g_spliceDisabled.store(true); TCS_LOGW(TCS_LOG " splice eval failed - disabled"); }
    return ok;
}

static bool isLibraryLoaded() {
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, kLib)) { found = true; break; }
    }
    fclose(fp);
    return found;
}

static bool TryHookEvalString() {
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_seHooked.load()) return true;
    if (!isLibraryLoaded()) return false;
    void* sym = DobbySymbolResolver(kLib, kSeEvalSym);
    if (!sym) { TCS_LOGW(TCS_LOG " DobbySymbolResolver miss"); return false; }
    if (DobbyHook(sym, reinterpret_cast<dobby_dummy_func_t>(hooked_seEval),
                  reinterpret_cast<dobby_dummy_func_t*>(&orig_seEval)) != 0) {
        TCS_LOGW(TCS_LOG " DobbyHook fail @%p", sym);
        return false;
    }
    g_seHooked.store(true);
    TCS_LOGI(TCS_LOG " hooked se::evalString @%p", sym);
    return true;
}

static void* EarlyHookThread(void* arg) {
    (void) arg;
    for (int i = 0; i < 3000; i++) {
        if (isLibraryLoaded() && TryHookEvalString()) {
            g_ready.store(true);
            bool detach = false;
            JNIEnv* env = GetEnv(&detach);
            if (env) { CacheJava(env); if (detach) g_vm->DetachCurrentThread(); }
            SyncJsState();
            TCS_LOGI(TCS_LOG " early hook ready iter=%d", i);
            return nullptr;
        }
        usleep(20 * 1000);
    }
    TCS_LOGW(TCS_LOG " early hook timeout");
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void) reserved;
    g_vm = vm;
    static std::atomic<bool> started{false};
    bool expect = false;
    if (started.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, EarlyHookThread, nullptr) == 0) {
            pthread_detach(th);
            TCS_LOGI(TCS_LOG " early hook thread started");
        }
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_tcswjdzz_TcswjdzzHooks_nativeSync(JNIEnv* env, jclass cls,
                                                       jint damage, jint inv, jint noad, jint speed) {
    (void) env; (void) cls;
    int d = clampInt(damage, 1, 1000);
    int sp = clampInt(speed, 1, 20);
    g_damage.store(d);
    g_inv.store(inv ? 1 : 0);
    g_noad.store(noad ? 1 : 0);
    g_speed.store(sp);
    if (g_ready.load()) SyncJsState();
    TCS_LOGI(TCS_LOG " state damage=%d inv=%d noAd=%d speed=%d", d, inv ? 1 : 0, noad ? 1 : 0, sp);
}