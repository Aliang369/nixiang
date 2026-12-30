// ============================================================================
//  山海幻境 4.6 TapTap — 新 mod-menu 私有 native hook（libshhj_hook.so）
//  复用旧 ShhjMod.cpp 的 Cocos JS 五处拼接；开关由 bootstrap ShhjHooks 提供。
// ============================================================================
#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>

#include "Dobby/dobby.h"

#define TPL_LOG "[Shhj]"
#define TPL_TARGET_LIB "libcocos2djs.so"
#define TPL_SE_EVAL "_ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Shhj", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Shhj", __VA_ARGS__)

static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_dmg100{false};
static std::atomic<bool> g_dmg5{false};
static std::atomic<bool> g_seHooked{false};
static thread_local bool g_inEvalSplice = false;

typedef bool (*SeEvalString_t)(void*, const char*, long, void*, const char*);
static SeEvalString_t orig_seEval = nullptr;

static bool ReplaceAll(std::string& s, const char* from, const char* to) {
    size_t fl = strlen(from);
    size_t pos = 0;
    bool any = false;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, fl, to);
        pos += strlen(to);
        any = true;
    }
    return any;
}

static std::string SpliceCombatJs(const char* src) {
    std::string s(src);
    bool changed = false;

    static char kPreamble[1400];
    static char kGetHurtFrom[100];
    static char kGetHurtFromSp[100];
    static char kGetHurtTo[1000];
    static char kGetHurtToSp[1000];
    static char kCurHp[700];
    static char kCurHpSp[750];
    static char kCreate[900];
    static char kCreateSp[950];
    static char kInvFrom[200];
    static char kInvTo[320];
    static char kBossFrom[120];
    static char kBossTo[280];
    static bool once = false;
    if (!once) {
        snprintf(
            kPreamble, sizeof(kPreamble),
            "/*starry_shhj_gxr*/window.__hack_ret=window.__hack_ret||{};"
            "window.__gxc=window.__gxc||{t:{},v:{}};"
            "window.GXR=function(n){if(window.__hack_ret[n])return!0;"
            "var c=window.__gxc,m=Date.now();"
            "if(!c.t[n]||m-c.t[n]>250){c.t[n]=m;try{c.v[n]=!!jsb.reflection."
            "callStaticMethod(\"%s\",\"get_ret\",\"(I)Z\",n)}catch(e){c.v[n]=!1}}"
            "return c.v[n];};"
            "window.GXD=function(){return window.GXR(3)?100:1;};"
            "window.GX5=function(m){if(!window.GXR(4)||!m)return 1;"
            "var b=m.ActivityWorldBoss||m.guildBoss||m.daoyun||m.waterFireBoss;"
            "return window.GXR(3)&&!b?1:5;};\n",
            "com.chx.shhj.AppActivity");

        snprintf(kGetHurtFrom, sizeof(kGetHurtFrom),
                 "e.prototype.getHurt=function(t,e,i){");
        snprintf(kGetHurtFromSp, sizeof(kGetHurtFromSp),
                 "e.prototype.getHurt = function(t, e, i) {");
        snprintf(
            kGetHurtTo, sizeof(kGetHurtTo),
            "e.prototype.getHurt=function(t,e,i){if(t&&t[2]<0&&t[3]&&"
            "t[3].camp==d.default.SELFCAMP&&this.camp!=d.default.SELFCAMP){"
            "var _m=window.GX5(E.default);_m>1&&(t[2]=Math.floor(_m*t[2]));}");
        snprintf(
            kGetHurtToSp, sizeof(kGetHurtToSp),
            "e.prototype.getHurt = function(t, e, i) {if (t && t[2] < 0 && t[3] && "
            "t[3].camp == d.default.SELFCAMP && this.camp != d.default.SELFCAMP) { "
            "var _m = window.GX5(E.default); _m > 1 && "
            "(t[2] = Math.floor(_m * t[2])); }");

        snprintf(
            kCurHp, sizeof(kCurHp),
            "this.curHp+=(f<0&&this.view.camp!=a.default.SELFCAMP&&!(_.default.ActivityWorldBoss||"
            "_.default.guildBoss||_.default.daoyun||_.default.waterFireBoss)&&window.GXD()>1?"
            "Math.floor(window.GXD()*f):f);");
        snprintf(
            kCurHpSp, sizeof(kCurHpSp),
            "this.curHp += (f < 0 && this.view.camp != a.default.SELFCAMP && "
            "!(_.default.ActivityWorldBoss || _.default.guildBoss || _.default.daoyun || "
            "_.default.waterFireBoss) && window.GXD() > 1 ? Math.floor(window.GXD() * f) : f);");

        snprintf(
            kCreate, sizeof(kCreate),
            "createNum(t[0],t[1],t[2]<0&&!(p.default.ActivityWorldBoss||p.default.guildBoss||"
            "p.default.daoyun||p.default.waterFireBoss)&&window.GXD()>1?Math.floor(window.GXD()*"
            "t[2]):t[2],t[4]");
        snprintf(
            kCreateSp, sizeof(kCreateSp),
            "createNum(t[0], t[1], t[2] < 0 && !(p.default.ActivityWorldBoss || "
            "p.default.guildBoss || p.default.daoyun || p.default.waterFireBoss) && "
            "window.GXD() > 1 ? Math.floor(window.GXD() * t[2]) : t[2], t[4]");

        snprintf(kInvFrom, sizeof(kInvFrom),
                 "if(this._hasEffectType[r.default.SKILLEFFECTSUBTYPE77]){");
        snprintf(
            kInvTo, sizeof(kInvTo),
            "if(this._hasEffectType[r.default.SKILLEFFECTSUBTYPE77]||"
            "(this.view.camp==a.default.SELFCAMP&&window.GXR(2))){");

        snprintf(kBossFrom, sizeof(kBossFrom),
                 "this.curHp+f<=0&&this.view.isBoss");
        snprintf(
            kBossTo, sizeof(kBossTo),
            "this.curHp+f*(!(_.default.ActivityWorldBoss||_.default.guildBoss||_.default.daoyun||"
            "_.default.waterFireBoss)?window.GXD():1)<=0&&this.view.isBoss");

        once = true;
    }

    if (s.find("starry_shhj_gxr") == std::string::npos &&
        (s.find("window.__require") != std::string::npos ||
         s.find("window.__require=") != std::string::npos)) {
        size_t p = s.find("window.__require");
        if (p != std::string::npos) {
            s.insert(p, kPreamble);
            changed = true;
            LOGI(TPL_LOG " spliced GXR/GXD/GX5 preamble");
        }
    }

    if (s.find("window.GX5(") == std::string::npos) {
        if (ReplaceAll(s, kGetHurtFrom, kGetHurtTo)) {
            changed = true;
            LOGI(TPL_LOG " spliced getHurt dmg5 (compact)");
        }
        if (ReplaceAll(s, kGetHurtFromSp, kGetHurtToSp)) {
            changed = true;
            LOGI(TPL_LOG " spliced getHurt dmg5 (spaced)");
        }
    }

    if (ReplaceAll(s, "this.curHp+=f;", kCurHp)) {
        changed = true;
        LOGI(TPL_LOG " spliced curHp (compact)");
    }
    if (ReplaceAll(s, "this.curHp += f;", kCurHpSp)) {
        changed = true;
        LOGI(TPL_LOG " spliced curHp (spaced)");
    }

    if (ReplaceAll(s, "createNum(t[0],t[1],t[2],t[4]", kCreate)) {
        changed = true;
        LOGI(TPL_LOG " spliced createNum (compact)");
    }
    if (ReplaceAll(s, "createNum(t[0], t[1], t[2], t[4]", kCreateSp)) {
        changed = true;
        LOGI(TPL_LOG " spliced createNum (spaced)");
    }

    if (s.find("window.GXR(2)") == std::string::npos) {
        if (ReplaceAll(s, kInvFrom, kInvTo)) {
            changed = true;
            LOGI(TPL_LOG " spliced tHurt inv");
        }
        const char* fromSp =
            "if (this._hasEffectType[r.default.SKILLEFFECTSUBTYPE77]) {";
        const char* toSp =
            "if (this._hasEffectType[r.default.SKILLEFFECTSUBTYPE77] || "
            "(this.view.camp == a.default.SELFCAMP && window.GXR(2))) {";
        if (ReplaceAll(s, fromSp, toSp)) {
            changed = true;
            LOGI(TPL_LOG " spliced tHurt inv (spaced)");
        }
    }

    if (s.find("this.view.isBoss") != std::string::npos &&
        s.find("window.GXD()") == std::string::npos) {
        if (ReplaceAll(s, kBossFrom, kBossTo)) {
            changed = true;
            LOGI(TPL_LOG " spliced boss kill check");
        }
        if (ReplaceAll(s, "this.curHp + f <= 0 && this.view.isBoss",
                       "this.curHp + f * (!(_.default.ActivityWorldBoss || "
                       "_.default.guildBoss || _.default.daoyun || "
                       "_.default.waterFireBoss) ? window.GXD() : 1) <= 0 && "
                       "this.view.isBoss")) {
            changed = true;
            LOGI(TPL_LOG " spliced boss kill check (spaced)");
        }
    }

    (void)changed;
    return s;
}

static bool hooked_seEval(void* thiz, const char* script, long length, void* ret,
                          const char* fileName) {
    if (!orig_seEval) return false;
    if (!script || g_inEvalSplice) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }

    long n = length;
    if (n < 0) n = (long)strlen(script);
    if (n < 24 || n > 48 * 1024 * 1024) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }

    auto has = [&](const char* needle) -> bool {
        size_t nl = strlen(needle);
        if ((size_t)n < nl) return false;
        return memmem(script, (size_t)n, needle, nl) != nullptr;
    };

    if (has("starry_shhj_")) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }

    bool interesting = has("window.__require") || has("curHp") || has("tHurt") ||
                       has("createNum") || has("SKILLEFFECTSUBTYPE77") ||
                       has("SELFCAMP");
    if (!interesting) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }

    std::string src(script, (size_t)n);
    std::string patched = SpliceCombatJs(src.c_str());
    if (patched == src) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }

    static std::atomic<int> spliceHits{0};
    int hits = ++spliceHits;
    LOGI(TPL_LOG " splice #%d len %zu→%zu file=%s", hits, src.size(), patched.size(),
         fileName ? fileName : "(null)");
    g_inEvalSplice = true;
    bool ok = orig_seEval(thiz, patched.c_str(), (long)patched.size(), ret, fileName);
    g_inEvalSplice = false;
    return ok;
}

static void* WatchThread(void*) {
    for (int i = 0; i < 30000; i++) {
        void* h = dlopen(TPL_TARGET_LIB, RTLD_NOW | RTLD_NOLOAD);
        if (h) {
            void* sym = dlsym(h, TPL_SE_EVAL);
            if (sym && !g_seHooked.load()) {
                if (DobbyHook(sym, (dobby_dummy_func_t)hooked_seEval,
                              (dobby_dummy_func_t*)&orig_seEval) == 0) {
                    g_seHooked.store(true);
                    LOGI(TPL_LOG " hooked se::evalString");
                    return nullptr;
                }
                LOGW(TPL_LOG " DobbyHook se::evalString failed");
            }
        }
        usleep(20 * 1000);
    }
    LOGW(TPL_LOG " se hook timeout");
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm;
    (void)reserved;
    pthread_t th;
    if (pthread_create(&th, nullptr, WatchThread, nullptr) == 0) pthread_detach(th);
    LOGI(TPL_LOG " hook loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_shhj_ShhjHooks_nativeSync(JNIEnv* env, jclass cls, jint inv,
                                                jint dmg100, jint dmg5) {
    (void)env;
    (void)cls;
    bool c1 = g_inv.exchange(inv != 0) != (inv != 0);
    bool c2 = g_dmg100.exchange(dmg100 != 0) != (dmg100 != 0);
    bool c3 = g_dmg5.exchange(dmg5 != 0) != (dmg5 != 0);
    bool changed = c1 || c2 || c3;
    if (changed) {
        LOGI(TPL_LOG " feature inv=%d dmg100=%d dmg5=%d", inv ? 1 : 0,
             dmg100 ? 1 : 0, dmg5 ? 1 : 0);
    }
}
