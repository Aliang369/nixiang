#include <jni.h>
#include <android/log.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <mutex>
#include <pthread.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "dobby.h"
#include "Sc33PatchJs.h"

#define SC33_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Sc33", __VA_ARGS__)
#define SC33_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Sc33", __VA_ARGS__)

static const char* kSc33Lib = "libcocos2djs.so";
static const char* kSc33SeEvalSym = "_ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_";

static JavaVM* g_vm = nullptr;
static std::mutex g_hookMutex;
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_seHooked{false};
static std::atomic<int> g_spliceHits{0};
static std::atomic<int> g_dmg{0};
static std::atomic<int> g_inv{0};
static std::atomic<int> g_aoe{0};
static std::atomic<int> g_atkMul{1};
static std::atomic<int> g_noAd{0};
static std::atomic<int> g_battleSpeed{1};
static thread_local bool t_inEvalSplice = false;

static jclass g_bridgeCls = nullptr;
static jmethodID g_bridgeEval = nullptr;

static JNIEnv* GetEnv(bool* needDetach) {
    if (needDetach) *needDetach = false;
    if (!g_vm) return nullptr;
    JNIEnv* env = nullptr;
    jint st = g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (st == JNI_OK) return env;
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

static void CacheBridge(JNIEnv* env) {
    if (!env || g_bridgeCls) return;
    jclass c = LoadAppClass(env, "com.starry.magic.sc33.Sc33JsBridge");
    if (c) {
        g_bridgeEval = env->GetStaticMethodID(c, "evalOnGLThread", "(Ljava/lang/String;)V");
        if (g_bridgeEval) g_bridgeCls = reinterpret_cast<jclass>(env->NewGlobalRef(c));
        env->DeleteLocalRef(c);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
}

static void EvalJs(const char* js) {
    if (!js || !g_vm) return;
    bool detach = false;
    JNIEnv* env = GetEnv(&detach);
    if (!env) return;
    CacheBridge(env);
    if (g_bridgeCls && g_bridgeEval) {
        jstring jjs = env->NewStringUTF(js);
        if (jjs) {
            env->CallStaticVoidMethod(g_bridgeCls, g_bridgeEval, jjs);
            env->DeleteLocalRef(jjs);
        }
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (detach) g_vm->DetachCurrentThread();
}

static void SyncJsState() {
    char js[1024];
    snprintf(js, sizeof(js),
             "(function(){try{var g=typeof globalThis!=='undefined'?globalThis:window;"
             "if(typeof g.__starrySc33Set==='function')g.__starrySc33Set(%d,%d,%d,%d,%d,%d);"
             "}catch(e){}})();",
             g_dmg.load() ? 1 : 0, g_inv.load() ? 1 : 0, g_aoe.load() ? 1 : 0,
             g_atkMul.load(), g_noAd.load() ? 1 : 0, g_battleSpeed.load());
    EvalJs(js);
}

static bool MemHas(const char* data, size_t size, const char* needle) {
    if (!data || !needle || !*needle) return false;
    return memmem(data, size, needle, strlen(needle)) != nullptr;
}

static bool Sc33IsIdentChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$';
}

static bool Sc33IsIdent(const std::string& t) {
    if (t.empty() || t.size() > 3) return false;
    for (char c : t) {
        if (!Sc33IsIdentChar(c)) return false;
    }
    return true;
}

static bool Sc33ParseParams(const std::string& s, size_t openParen,
                            std::vector<std::string>& out) {
    if (openParen >= s.size() || s[openParen] != '(') return false;
    size_t close = s.find(')', openParen);
    if (close == std::string::npos || close - openParen > 160) return false;
    std::string body = s.substr(openParen + 1, close - openParen - 1);
    out.clear();
    size_t start = 0;
    while (true) {
        size_t c = body.find(',', start);
        std::string t = (c == std::string::npos) ? body.substr(start) : body.substr(start, c - start);
        size_t a = t.find_first_not_of(" \t\r\n");
        size_t b = t.find_last_not_of(" \t\r\n");
        if (a == std::string::npos) return false;
        out.push_back(t.substr(a, b - a + 1));
        if (c == std::string::npos) break;
        start = c + 1;
    }
    return true;
}

/* FightChangeEntityHp：结构派生形参/局部变量名，插入时使用 window 状态缓存。 */
static bool Sc33DeriveFightVars(const std::string& s, size_t& insertPos, std::string& em,
                                std::string& neg, std::string& opts, std::string& extra) {
    static const char* kHead = "prototype.FightChangeEntityHp = function(";
    size_t h = s.find(kHead);
    if (h == std::string::npos) return false;
    std::vector<std::string> ps;
    if (!Sc33ParseParams(s, h + strlen(kHead) - 1, ps) || ps.size() != 5) return false;
    for (const std::string& p : ps) {
        if (!Sc33IsIdent(p)) return false;
    }
    extra = ps[4];
    const std::string dmg = ps[2];

    size_t winEnd = std::min(s.size(), h + 16384);
    std::string win = s.substr(h, winEnd - h);

    size_t vp = std::string::npos;
    for (size_t fp = win.find("&& "); fp != std::string::npos; fp = win.find("&& ", fp + 1)) {
        size_t b = fp + 3, e2 = b;
        while (e2 < win.size() && Sc33IsIdentChar(win[e2])) ++e2;
        std::string cand = win.substr(b, e2 - b);
        if (cand.empty() || !Sc33IsIdent(cand)) continue;
        std::string self = cand + ".force, ";
        if (win.compare(fp + 3, self.size(), self) != 0) continue;
        size_t after = fp + 3 + self.size();
        size_t idEnd = after;
        while (idEnd < win.size() && Sc33IsIdentChar(win[idEnd])) ++idEnd;
        if (idEnd == after) continue;
        std::string tail = " = " + cand + " && " + cand + ".trueDmg";
        if (win.compare(idEnd, tail.size(), tail) != 0) continue;
        vp = fp;
        opts = cand;
        break;
    }
    if (vp == std::string::npos) return false;

    std::string negPat = "= " + dmg + " < 0,";
    size_t np = win.find(negPat, vp);
    if (np == std::string::npos) return false;
    size_t e3 = np;
    while (e3 > 0 && (win[e3 - 1] == ' ' || win[e3 - 1] == '\t' || win[e3 - 1] == '\n')) --e3;
    size_t b2 = e3;
    while (b2 > 0 && Sc33IsIdentChar(win[b2 - 1])) --b2;
    neg = win.substr(b2, e3 - b2);
    if (!Sc33IsIdent(neg)) return false;

    size_t semi = win.find(';', np);
    if (semi == std::string::npos) return false;

    static const char* kEmPat = ".EntityManager.Ins";
    size_t e = win.find(kEmPat);
    if (e == std::string::npos) return false;
    size_t b3 = e;
    while (b3 > 0 && Sc33IsIdentChar(win[b3 - 1])) --b3;
    em = win.substr(b3, e - b3);
    if (!Sc33IsIdent(em)) return false;

    insertPos = h + semi + 1;
    return true;
}

static std::string BuildFightHook(const char* em, const char* neg, const char* opts,
                                  const char* extra) {
    const std::string E(em), N(neg), O(opts), X(extra);
    std::string h;
    h += "var isChecked_RET_aoeAll=window.__starrySc33On(3);";
    h += "if(isChecked_RET_aoeAll&&!this._aoeAllEnemiesRunning&&" + N + "&&t&&t.monsterCfg){";
    h += "var aoeCaster=" + E + ".EntityManager.Inst().GetEntity(e);";
    h += "if(aoeCaster&&aoeCaster.heroCfg){this._aoeAllEnemiesRunning=!0;try{";
    h += "var aoeMap=" + E + ".EntityManager.Inst().entityMap;";
    h += "aoeMap&&aoeMap.forEach(function(aoeEnt){";
    h += "if(aoeEnt&&aoeEnt!==t&&!aoeEnt.IsDead&&aoeEnt.monsterCfg)";
    h += "this.FightChangeEntityHp(aoeEnt,e,i," + O + "," + X + ");},this);";
    h += "}finally{this._aoeAllEnemiesRunning=!1;}}}";
    h += "var isChecked_RET_dmg100=window.__starrySc33On(1);";
    h += "var isChecked_RET_dmg0=window.__starrySc33On(2);";
    h += "var _sc33Fc=" + E + ".EntityManager.Inst().GetEntity(e);";
    h += "if(isChecked_RET_dmg100&&_sc33Fc&&_sc33Fc.heroCfg&&" + N + "&&t&&t.monsterCfg)i*=100;";
    h += "if(isChecked_RET_dmg0&&t&&t.heroCfg&&" + N + ")i=0;";
    return h;
}

static bool TryInsertFightHook(std::string& s) {
    size_t pos = 0;
    std::string em, neg, opts, extra;
    if (!Sc33DeriveFightVars(s, pos, em, neg, opts, extra)) return false;
    std::string hook = BuildFightHook(em.c_str(), neg.c_str(), opts.c_str(), extra.c_str());
    s.insert(pos, hook);
    SC33_LOGI("[Sc33] fight hook auto em=%s neg=%s opts=%s extra=%s @%zu",
              em.c_str(), neg.c_str(), opts.c_str(), extra.c_str(), pos);
    return true;
}

/* DamageCommonCalcFinal：结构派生 caster/target，并在 baseDmg 赋值后放大/归零。 */
static bool Sc33DeriveBaseDmgVars(const std::string& s, size_t& insertPos, std::string& tgt,
                                  std::string& caster) {
    static const char* kAnchor = "t = u.baseDmg;";
    size_t a = s.find(kAnchor);
    if (a == std::string::npos) return false;
    static const char* kHead = "DamageCommonCalcFinal = function(";
    size_t h = s.rfind(kHead, a);
    if (h == std::string::npos || a - h > 20000) return false;
    std::vector<std::string> ps;
    if (!Sc33ParseParams(s, h + strlen(kHead) - 1, ps) || ps.size() != 9) return false;
    for (const std::string& p : ps) {
        if (!Sc33IsIdent(p)) return false;
    }
    caster = ps[4];
    tgt = ps[5];
    if (tgt == caster) return false;
    insertPos = a + strlen(kAnchor);
    return true;
}

static std::string BuildBaseDmgHook(const char* tgt, const char* caster) {
    const std::string T(tgt), C(caster);
    return std::string("var isChecked_RET_dmg100=window.__starrySc33On(1);")
         + "if(isChecked_RET_dmg100&&" + C + "&&" + C + ".heroCfg&&" + T + "&&" + T
         + ".monsterCfg)t*=100;"
         + "var isChecked_RET_dmg0=window.__starrySc33On(2);"
         + "if(isChecked_RET_dmg0&&" + T + "&&" + T + ".heroCfg)t=0;";
}

static bool TryInsertBaseDmgHook(std::string& s) {
    size_t pos = 0;
    std::string tgt, caster;
    if (!Sc33DeriveBaseDmgVars(s, pos, tgt, caster)) return false;
    std::string hook = BuildBaseDmgHook(tgt.c_str(), caster.c_str());
    s.insert(pos, hook);
    SC33_LOGI("[Sc33] baseDmg hook auto tgt=%s caster=%s @%zu", tgt.c_str(), caster.c_str(), pos);
    return true;
}

/* 攻速：只改 CalcFinalAtkSpeedValue 的封顶后乘区，保留旧版 bossFakeControl 守卫。 */
static bool TryInsertAtkHook(std::string& s) {
    if (s.find("__starrySc33GetAtk") != std::string::npos) return true;
    static const char* kAnchor = "e = Math.min(e, i);\nreturn Math.max(e, .01);";
    size_t pos = s.find(kAnchor);
    if (pos == std::string::npos) return false;
    size_t fn = s.rfind("CalcFinalAtkSpeedValue", pos);
    if (fn == std::string::npos || pos - fn > 900) return false;
    std::string hook = std::string(kSc33AtkRead) + kSc33AtkApply + "return Math.max(e, .01);";
    s.replace(pos, strlen(kAnchor), hook.c_str());
    SC33_LOGI("[Sc33] atk hook in CalcFinalAtkSpeedValue @%zu", pos);
    return true;
}

/* 全局战斗加速：用 getter/setter 保留游戏自带倍速 base，并把 mod 1-5x 乘进所有读取点。 */
static bool TryInsertSpeedHook(std::string& s) {
    if (s.find("__sc33BaseFightScale") != std::string::npos) return true;
    static const char* kAnchor = "\nt.FightScaleBonus = 1;";
    size_t pos = s.find(kAnchor);
    if (pos == std::string::npos) return false;
    if (s.find(kAnchor, pos + strlen(kAnchor)) != std::string::npos) {
        SC33_LOGW("[Sc33] FightScaleBonus init anchor ambiguous");
        return false;
    }
    std::string repl = std::string("\n") + kSc33SpeedReplace;
    s.replace(pos, strlen(kAnchor), repl.c_str());
    SC33_LOGI("[Sc33] battle speed hook in FightConst @%zu", pos);
    return true;
}

static std::string SpliceCombatJs(const char* src, bool* fightOk, bool* baseDmgOk,
                                  bool* atkOk, bool* speedOk) {
    std::string s(src);
    *fightOk = TryInsertFightHook(s);
    *baseDmgOk = TryInsertBaseDmgHook(s);
    *atkOk = TryInsertAtkHook(s);
    *speedOk = TryInsertSpeedHook(s);
    if (!*fightOk && !*baseDmgOk && !*atkOk && !*speedOk) return std::string(src);

    char prefix[8192];
    int n = snprintf(prefix, sizeof(prefix), kSc33PrefixFmt,
                     g_dmg.load() ? 1 : 0, g_inv.load() ? 1 : 0, g_aoe.load() ? 1 : 0,
                     g_noAd.load() ? 1 : 0, g_atkMul.load(), g_battleSpeed.load());
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(prefix)) {
        SC33_LOGW("[Sc33] prefix buffer overflow n=%d", n);
        return std::string(src);
    }
    s.insert(0, prefix, static_cast<size_t>(n));
    return s;
}

typedef bool (*SeEvalString_t)(void* thiz, const char* script, long length, void* ret, const char* fileName);
static SeEvalString_t orig_seEval = nullptr;

static bool hooked_seEval(void* thiz, const char* script, long length, void* ret,
                          const char* fileName) {
    if (!orig_seEval) return false;
    if (!script || t_inEvalSplice) return orig_seEval(thiz, script, length, ret, fileName);
    long n = length >= 0 ? length : static_cast<long>(strlen(script));
    if (n < 1024 * 1024 || n > 48 * 1024 * 1024) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    if (MemHas(script, static_cast<size_t>(n), kSc33PatchMarker)) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    if (!MemHas(script, static_cast<size_t>(n), "FightChangeEntityHp") ||
        !MemHas(script, static_cast<size_t>(n), "FightScaleBonus")) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    bool f = false, b = false, a = false, sp = false;
    std::string patched = SpliceCombatJs(script, &f, &b, &a, &sp);
    if (!f && !b && !a && !sp) {
        SC33_LOGW("[Sc33] combat keywords hit but splice anchors missed len=%ld", n);
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    int hit = g_spliceHits.fetch_add(1) + 1;
    SC33_LOGI("[Sc33] combat splice #%d len=%ld->%zu fight=%d baseDmg=%d atk=%d speed=%d file=%s",
              hit, n, patched.size(), f ? 1 : 0, b ? 1 : 0, a ? 1 : 0, sp ? 1 : 0,
              fileName ? fileName : "(null)");
    t_inEvalSplice = true;
    bool ok = orig_seEval(thiz, patched.c_str(), static_cast<long>(patched.size()), ret, fileName);
    t_inEvalSplice = false;
    if (!ok) SC33_LOGW("[Sc33] splice eval failed");
    return ok;
}

static bool isLibraryLoaded() {
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, kSc33Lib)) { found = true; break; }
    }
    fclose(fp);
    return found;
}

static void* ResolveLibSymbol(const char* lib, const char* sym) {
    void* h = dlopen(lib, RTLD_NOW | RTLD_NOLOAD);
    if (!h) h = dlopen(lib, RTLD_NOW);
    if (!h) {
        SC33_LOGW("[Sc33] dlopen(%s) failed: %s", lib, dlerror());
        return nullptr;
    }
    void* p = dlsym(h, sym);
    if (p) SC33_LOGI("[Sc33] dlsym ok %s @%p", sym, p);
    else SC33_LOGW("[Sc33] dlsym miss %s in %s", sym, lib);
    return p;
}

static bool TryHookEvalString() {
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_seHooked.load()) return true;
    if (!isLibraryLoaded()) return false;
    void* sym = ResolveLibSymbol(kSc33Lib, kSc33SeEvalSym);
    if (!sym) return false;
    if (DobbyHook(sym, reinterpret_cast<dobby_dummy_func_t>(hooked_seEval),
                  reinterpret_cast<dobby_dummy_func_t*>(&orig_seEval)) != 0) {
        SC33_LOGW("[Sc33] DobbyHook fail @%p", sym);
        return false;
    }
    g_seHooked.store(true);
    SC33_LOGI("[Sc33] hooked se::evalString @%p", sym);
    return true;
}

static void* EarlyHookThread(void* arg) {
    (void) arg;
    for (int i = 0; i < 3000; i++) {
        if (isLibraryLoaded() && TryHookEvalString()) {
            g_ready.store(true);
            SC33_LOGI("[Sc33] early hook ready iter=%d", i);
            SyncJsState();
            return nullptr;
        }
        usleep(20 * 1000);
    }
    SC33_LOGW("[Sc33] early hook timeout");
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
            SC33_LOGI("[Sc33] early hook thread started");
        } else {
            SC33_LOGW("[Sc33] early hook pthread_create failed");
        }
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_sc33_Sc33Hooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv,
                                                jint aoe, jint atk, jint noad, jint speed) {
    (void) env; (void) cls;
    int atkMul = atk < 1 ? 1 : (atk > 10 ? 10 : atk);
    int sp = speed < 1 ? 1 : (speed > 5 ? 5 : speed);
    g_dmg.store(dmg != 0 ? 1 : 0);
    g_inv.store(inv != 0 ? 1 : 0);
    g_aoe.store(aoe != 0 ? 1 : 0);
    g_atkMul.store(atkMul);
    g_noAd.store(noad != 0 ? 1 : 0);
    g_battleSpeed.store(sp);
    if (g_ready.load()) SyncJsState();
    SC33_LOGI("[Sc33] state dmg=%d inv=%d aoe=%d atk=%d noad=%d speed=%d",
              dmg != 0 ? 1 : 0, inv != 0 ? 1 : 0, aoe != 0 ? 1 : 0, atkMul,
              noad != 0 ? 1 : 0, sp);
}
