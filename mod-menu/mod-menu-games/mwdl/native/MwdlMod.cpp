#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <pthread.h>
#include <unistd.h>

#include "dobby.h"

#define MWDL_LOG "[Mwdl]"
#define MWDL_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Mwdl", __VA_ARGS__)
#define MWDL_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Mwdl", __VA_ARGS__)

static const char* kMwdlLib = "libcocos2djs.so";
static const char* kMwdlSeEvalSym = "_ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_";
static const char* kMwdlHooks = "com.starry.magic.mwdl.MwdlHooks";
static const char* kMarker = "starry_mwdl_";

static std::mutex g_hookMutex;
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_seHooked{false};
static std::atomic<bool> g_spliceDisabled{false};
static std::atomic<int> g_spliceHits{0};
static std::atomic<int> g_dmg{1};
static std::atomic<int> g_inv{0};
static std::atomic<int> g_speed{1};
static std::atomic<int> g_ultra{0};
static std::atomic<int> g_autoFight{0};
static std::atomic<int> g_pickAll{0};
static std::atomic<int> g_kill{0};
static thread_local bool t_inEvalSplice = false;

static std::string jret(int index) {
    char buf[320];
    snprintf(buf, sizeof(buf),
             "jsb.reflection.callStaticMethod(\"%s\",\"get_ret\",\"(I)Z\",%d)",
             kMwdlHooks, index);
    return std::string(buf);
}

static std::string jval(int index) {
    char buf[320];
    snprintf(buf, sizeof(buf),
             "jsb.reflection.callStaticMethod(\"%s\",\"get_val\",\"(I)F\",%d)",
             kMwdlHooks, index);
    return std::string(buf);
}

static bool Contains(const std::string& s, const char* needle) {
    return s.find(needle) != std::string::npos;
}

static int CountOf(const std::string& s, const char* needle) {
    int count = 0;
    size_t pos = 0;
    const size_t len = strlen(needle);
    while ((pos = s.find(needle, pos)) != std::string::npos) {
        count++;
        pos += len;
    }
    return count;
}

static std::string UnitGuard(const char* unit, const char* receiver) {
    std::string r(receiver);
    std::string u(unit);
    return r + ".unitType===" + u + ".Hero||" +
           r + ".unitType===" + u + ".Summon||" +
           r + ".unitType===" + u + ".Guardian||" +
           r + ".unitType===" + u + ".Player||" +
           r + ".unitType===" + u + ".ParasyteGuardian";
}

static bool ReplaceExact(std::string& s, const char* anchor, const std::string& repl,
                         int expectedCount, const char* name) {
    int count = CountOf(s, anchor);
    if (count != expectedCount) {
        MWDL_LOGW(MWDL_LOG " anchor count mismatch %s: got=%d expected=%d",
                  name, count, expectedCount);
        return false;
    }
    size_t pos = 0;
    if (expectedCount == 1) {
        pos = s.find(anchor);
        s.replace(pos, strlen(anchor), repl);
        return true;
    }
    pos = 0;
    size_t advance = 0;
    for (int i = 0; i < expectedCount; i++) {
        pos = s.find(anchor, advance);
        if (pos == std::string::npos) return false;
        s.replace(pos, strlen(anchor), repl);
        advance = pos + repl.size();
    }
    return true;
}

static bool BuildMainSplice(std::string& s) {
    const std::string r7 = jret(7);
    const std::string r2 = jret(2);
    const std::string v1 = jval(1);
    const std::string v3 = jval(3);
    const std::string r4 = jret(4);
    const std::string r5 = jret(5);
    const std::string r6 = jret(6);
    const std::string guard = UnitGuard("HI", "_su");
    const std::string self = UnitGuard("HI", "this");

    std::string damage = std::string("/*starry_mwdl_kh*/var _su=i.sourceUnit;if(_su&&(") + guard + ")){" +
        "if(" + r7 + "){i.target&&(i.target.executed=!0,i.target.hp=0)}" +
        "else{var _dm=" + v1 + ";_dm>1&&(P*=Math.min(_dm,1000))}}" +
        "if(_su&&_su.unitType===HI.Monster&&" + r2 + "){P=0}" +
        "i.target.damage=P}";
    std::string speed = std::string("/*starry_mwdl_spd*/function(n){try{var m=") + v3 +
        ";m>1&&(" + self + ")&&(n*=m)}catch(_e){}return " +
        "n}.call(this,this.AttributeComponent.getAttr(Vw.MOV_SPEED)*t)}";
    std::string tick = std::string("/*starry_mwdl_uls*/ ") + r4 + "&&(" + self + ")&&" +
        "(this.SkillComponent.reduceAllSkillColdDown(1e9)," +
        "this.ActiveSkillComponent&&" +
        "this.ActiveSkillComponent.reduceAllSkillColdDown(1e9)), ";
    std::string autoFight = std::string("/*starry_mwdl_af*/checkAutoFightSetting=function(){") +
        "var t=jx.getService(rE);if(" + r5 + "||t.enabled){";
    std::string afGuard = std::string("/*starry_mwdl_afg*/if(this.aiController.finished()&&!") +
        r5 + ")return this._autoFightFinished=!0,void t.tryFightNext();";
    std::string pickAll = std::string("/*starry_mwdl_pall*/if(") + r6 +
        "||this._fight.getHasPet())this._inRangeDropLoots=this._loots;";

    const char* kDamageAnchor = "i.target.damage=P}";
    const char* kSpeedAnchor = "this.AttributeComponent.getAttr(Vw.MOV_SPEED)*t}";
    const char* kTickAnchor = "this.isDormant||(this.SkillComponent.tick(t)";
    const char* kAutoAnchor =
        "checkAutoFightSetting=function(){var t=jx.getService(rE);if(t.enabled){";
    const char* kGuardAnchor =
        "if(this.aiController.finished())return this._autoFightFinished=!0,void t.tryFightNext();";
    const char* kPickAnchor = "if(this._fight.getHasPet())this._inRangeDropLoots=this._loots;";
    const char* kCheatAnchor = "t.prototype.onStageCheat=function(t){";

    if (!ReplaceExact(s, kDamageAnchor, damage, 1, "damage")) return false;
    if (!ReplaceExact(s, kSpeedAnchor, speed, 1, "speed")) return false;
    if (CountOf(s, kTickAnchor) != 2) {
        MWDL_LOGW(MWDL_LOG " anchor count mismatch tick (expected 2)");
        return false;
    }
    {
        size_t p = s.find(kTickAnchor);
        size_t paren = s.find('(', p);
        if (paren == std::string::npos) return false;
        s.insert(paren + 1, tick);
    }
    if (!ReplaceExact(s, kAutoAnchor, autoFight, 1, "auto_fight")) return false;
    if (!ReplaceExact(s, kGuardAnchor, afGuard, 1, "af_guard")) return false;
    if (!ReplaceExact(s, kPickAnchor, pickAll, 2, "pick_all")) return false;
    size_t cp = s.find(kCheatAnchor);
    if (cp == std::string::npos || s.find(kCheatAnchor, cp + 1) != std::string::npos) {
        MWDL_LOGW(MWDL_LOG " anchor count mismatch cheat");
        return false;
    }
    size_t body = cp + strlen(kCheatAnchor);
    size_t end = s.find('}', body);
    if (end == std::string::npos) return false;
    s.replace(cp, end - cp + 1,
              "/*starry_mwdl_nocheat_stage*/t.prototype.onStageCheat=function(t){}");
    return true;
}

static bool BuildLzSplice(std::string& s) {
    const std::string r4 = jret(4);
    const std::string r6 = jret(6);
    const std::string self = UnitGuard("W", "this");
    std::string tick = std::string("/*starry_mwdl_uls*/ ") + r4 + "&&(" + self + ")&&" +
        "(this.SkillComponent.reduceAllSkillColdDown(1e9)," +
        "this.ActiveSkillComponent&&" +
        "this.ActiveSkillComponent.reduceAllSkillColdDown(1e9)), ";
    std::string pickAll = std::string("/*starry_mwdl_pall*/if(") + r6 +
        "||this._fight.getHasPet())this._inRangeDropLoots=this._loots;";
    const char* kTickAnchor = "this.isDormant||(this.SkillComponent.tick(t)";
    const char* kPickAnchor = "if(this._fight.getHasPet())this._inRangeDropLoots=this._loots;";
    if (CountOf(s, kTickAnchor) != 2) {
        MWDL_LOGW(MWDL_LOG " anchor count mismatch lz tick (expected 2)");
        return false;
    }
    if (!Contains(s, "}(W||(W={}))") || CountOf(s, kPickAnchor) != 1) {
        MWDL_LOGW(MWDL_LOG " lz namespace/signature incomplete");
        return false;
    }
    {
        size_t p = s.find(kTickAnchor);
        size_t paren = s.find('(', p);
        if (paren == std::string::npos) return false;
        s.insert(paren + 1, tick);
    }
    if (!ReplaceExact(s, kPickAnchor, pickAll, 1, "lz pick_all")) return false;
    return true;
}

static bool BuildSpliced(const char* src, size_t size, std::string* out, const char** kind) {
    std::string s(src, size);
    if (Contains(s, "i.target.damage=P}")) {
        if (!BuildMainSplice(s)) return false;
        *kind = "main";
        *out = std::move(s);
        return true;
    }
    if (Contains(s, "}(W||(W={}))") && Contains(s, "this.isDormant||(this.SkillComponent.tick(t)") &&
        Contains(s, "if(this._fight.getHasPet())this._inRangeDropLoots=this._loots;")) {
        if (!BuildLzSplice(s)) return false;
        *kind = "lz";
        *out = std::move(s);
        return true;
    }
    return false;
}

typedef bool (*SeEvalString_t)(void* thiz, const char* script, long length, void* ret,
                               const char* fileName);
static SeEvalString_t orig_seEval = nullptr;

static bool hooked_seEval(void* thiz, const char* script, long length, void* ret,
                          const char* fileName) {
    if (!orig_seEval) return false;
    if (!script || t_inEvalSplice || g_spliceDisabled.load()) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    long n = length;
    if (n < 0) n = static_cast<long>(strlen(script));
    if (n < 32 || n > 48 * 1024 * 1024) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    if (memmem(script, (size_t)n, kMarker, strlen(kMarker)) != nullptr) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    bool interesting =
        memmem(script, (size_t)n, "i.target.damage=P}", strlen("i.target.damage=P}")) != nullptr ||
        memmem(script, (size_t)n, "this.isDormant||(this.SkillComponent.tick(t)",
               strlen("this.isDormant||(this.SkillComponent.tick(t)")) != nullptr;
    if (!interesting) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    std::string patched;
    const char* kind = nullptr;
    if (!BuildSpliced(script, (size_t)n, &patched, &kind)) {
        g_spliceDisabled.store(true);
        MWDL_LOGW(MWDL_LOG " splice disabled: expected anchor set incomplete");
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    int hit = g_spliceHits.fetch_add(1) + 1;
    long delta = (long)patched.size() - n;
    MWDL_LOGI(MWDL_LOG " combat splice #%d len %ld->%zu delta=%ld kind=%s file=%s",
              hit, n, patched.size(), delta, kind, fileName ? fileName : "(null)");
    t_inEvalSplice = true;
    bool ok = orig_seEval(thiz, patched.c_str(), (long)patched.size(), ret, fileName);
    t_inEvalSplice = false;
    if (!ok) {
        g_spliceDisabled.store(true);
        MWDL_LOGW(MWDL_LOG " splice eval failed - disabled");
    }
    return ok;
}

static bool isLibraryLoaded() {
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, kMwdlLib)) { found = true; break; }
    }
    fclose(fp);
    return found;
}

static bool TryHookEvalString() {
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_seHooked.load()) return true;
    if (!isLibraryLoaded()) return false;
    void* sym = DobbySymbolResolver(kMwdlLib, kMwdlSeEvalSym);
    if (!sym) {
        MWDL_LOGW(MWDL_LOG " DobbySymbolResolver miss");
        return false;
    }
    if (DobbyHook(sym, reinterpret_cast<dobby_dummy_func_t>(hooked_seEval),
                  reinterpret_cast<dobby_dummy_func_t*>(&orig_seEval)) != 0) {
        MWDL_LOGW(MWDL_LOG " DobbyHook fail @%p", sym);
        return false;
    }
    g_seHooked.store(true);
    MWDL_LOGI(MWDL_LOG " hooked se::evalString @%p", sym);
    return true;
}

static void* EarlyHookThread(void* arg) {
    (void)arg;
    for (int i = 0; i < 3000; i++) {
        if (TryHookEvalString()) {
            g_ready.store(true);
            MWDL_LOGI(MWDL_LOG " early hook ready iter=%d", i);
            return nullptr;
        }
        usleep(20 * 1000);
    }
    MWDL_LOGW(MWDL_LOG " early hook timeout");
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm;
    (void)reserved;
    static std::atomic<bool> started{false};
    bool expect = false;
    if (started.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, EarlyHookThread, nullptr) == 0) {
            pthread_detach(th);
            MWDL_LOGI(MWDL_LOG " early hook thread started");
        }
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_mwdl_MwdlHooks_nativeSync(JNIEnv* env, jclass cls,
                                                jint damage, jint invincible, jint speed,
                                                jint infiniteSkill, jint autoFight,
                                                jint pickAll, jint kill) {
    (void)env;
    (void)cls;
    int dmg = damage < 1 ? 1 : (damage > 1000 ? 1000 : damage);
    int sp = speed < 1 ? 1 : (speed > 10 ? 10 : speed);
    g_dmg.store(dmg); g_inv.store(invincible ? 1 : 0); g_speed.store(sp);
    g_ultra.store(infiniteSkill ? 1 : 0); g_autoFight.store(autoFight ? 1 : 0);
    g_pickAll.store(pickAll ? 1 : 0); g_kill.store(kill ? 1 : 0);
    MWDL_LOGI(MWDL_LOG " state dmg=%d inv=%d speed=%d uls=%d af=%d pick=%d kill=%d ready=%d",
              dmg, invincible ? 1 : 0, sp, infiniteSkill ? 1 : 0, autoFight ? 1 : 0,
              pickAll ? 1 : 0, kill ? 1 : 0, g_ready.load() ? 1 : 0);
}
