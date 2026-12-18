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
#include "GyzwPatchJs.h"

#define GYZW_LOG "[Gyzw]"
#define GYZW_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Gyzw", __VA_ARGS__)
#define GYZW_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Gyzw", __VA_ARGS__)

static const char* kGyzwLib = "libcocos2djs.so";
static const char* kGyzwSeEvalSym = "_ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_";

static JavaVM* g_vm = nullptr;
static std::mutex g_hookMutex;
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_seHooked{false};
static std::atomic<bool> g_spliceDisabled{false};
static std::atomic<bool> g_dumped{false};
static std::atomic<int> g_spliceHits{0};
static std::atomic<int> g_dmg{0};
static std::atomic<int> g_inv{0};
static std::atomic<int> g_speedLvl{1};
static std::atomic<int> g_noAd{0};
static thread_local bool t_inEvalSplice = false;

static jclass g_hooksCls = nullptr;
static jmethodID g_hooksGetRet = nullptr;
static jmethodID g_hooksGetVal = nullptr;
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
        jclass c = LoadAppClass(env, "com.starry.magic.gyzw.GyzwHooks");
        if (c) {
            g_hooksGetRet = env->GetStaticMethodID(c, "getRet", "(I)Z");
            g_hooksGetVal = env->GetStaticMethodID(c, "getVal", "(I)I");
            if (g_hooksGetRet && g_hooksGetVal) g_hooksCls = reinterpret_cast<jclass>(env->NewGlobalRef(c));
            env->DeleteLocalRef(c);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
    if (!g_bridgeCls) {
        jclass c = LoadAppClass(env, "com.starry.magic.gyzw.GyzwJsBridge");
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

static void SyncJsState() {
    char js[512];
    snprintf(js, sizeof(js),
             "(function(){try{var g=typeof globalThis!=='undefined'?globalThis:window;"
             "var s=g.__starryGyzwState=g.__starryGyzwState||{};"
             "s.ret=s.ret||{};s.val=s.val||{};"
             "s.ret[0]=%d;s.ret[1]=%d;s.ret[2]=%d;s.ret[3]=%d;s.val[2]=%d;"
             "g.__starryGyzwOn=g.__starryGyzwOn||function(n){return !!s.ret[n];};"
             "g.__starryGyzwVal=g.__starryGyzwVal||function(n){var v=s.val[n]|0;return v>0?v:1;};"
             "}catch(e){}})();",
             g_dmg.load() ? 1 : 0, g_inv.load() ? 1 : 0,
             g_speedLvl.load() > 1 ? 1 : 0, g_noAd.load() ? 1 : 0,
             g_speedLvl.load());
    EvalJs(js);
}

static bool MemHas(const char* data, size_t size, const char* needle) {
    if (!data || !needle || !*needle) return false;
    return memmem(data, size, needle, strlen(needle)) != nullptr;
}

static bool ReplaceRequired(std::string& script, const char* anchor,
                            const char* replacement, const char* name) {
    const size_t pos = script.find(anchor);
    if (pos == std::string::npos) {
        GYZW_LOGW(GYZW_LOG " anchor missing: %s", name);
        return false;
    }
    if (script.find(anchor, pos + 1) != std::string::npos) {
        GYZW_LOGW(GYZW_LOG " anchor ambiguous (%s)", name);
        return false;
    }
    script.replace(pos, strlen(anchor), replacement);
    return true;
}

static bool CaptureAlias(const std::string& script, size_t anchorPos, std::string* out) {
    static const char* kNeedle = ".BtConst.EUnitType.";
    const size_t kNeedleLen = strlen(kNeedle);
    const size_t kWin = 64 * 1024;
    auto identBefore = [&](size_t dotPos, std::string* id) -> bool {
        size_t i = dotPos;
        while (i > 0) {
            char c = script[i - 1];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '$') i--;
            else break;
        }
        if (i == dotPos) return false;
        *id = script.substr(i, dotPos - i);
        return !id->empty();
    };
    std::string fwd, bwd;
    size_t from = anchorPos;
    size_t to = (anchorPos + kWin < script.size()) ? anchorPos + kWin : script.size();
    size_t p = script.find(kNeedle, from);
    if (p != std::string::npos && p < to) identBefore(p, &fwd);
    size_t lo = (anchorPos > kWin) ? anchorPos - kWin : 0;
    size_t q = script.rfind(kNeedle, anchorPos);
    if (q != std::string::npos && q >= lo) identBefore(q, &bwd);
    if (!fwd.empty() && !bwd.empty()) {
        if (fwd == bwd) { *out = fwd; return true; }
        *out = (p - anchorPos <= anchorPos - q) ? fwd : bwd;
        return true;
    }
    if (!fwd.empty()) { *out = fwd; return true; }
    if (!bwd.empty()) { *out = bwd; return true; }
    std::string best;
    int bestHits = 0;
    size_t i = 0;
    while ((i = script.find(kNeedle, i)) != std::string::npos) {
        std::string id;
        if (identBefore(i, &id)) {
            if (id == best) bestHits++;
            else if (best.empty()) { best = id; bestHits = 1; }
        }
        i += kNeedleLen;
    }
    if (!best.empty()) { *out = best; return true; }
    return false;
}

static bool BuildHotPatch(const char* src, size_t size, std::string* out) {
    std::string script;
    script.reserve(size + 4096);
    script.append(src, size);
    size_t a1 = script.find(kGyzwAnchor1);
    size_t a2 = script.find(kGyzwAnchor2);
    std::string alias1, alias2;
    if (a1 == std::string::npos || a2 == std::string::npos ||
        !CaptureAlias(script, a1, &alias1) || !CaptureAlias(script, a2, &alias2)) {
        GYZW_LOGW(GYZW_LOG " BtConst alias capture failed (a1=%s a2=%s) — abort splice",
                  alias1.c_str(), alias2.c_str());
        return false;
    }
    GYZW_LOGI(GYZW_LOG " alias1=%s alias2=%s", alias1.c_str(), alias2.c_str());
    char repl1[1024];
    snprintf(repl1, sizeof(repl1), kGyzwRepl1Fmt, alias1.c_str());
    char repl2[1024];
    snprintf(repl2, sizeof(repl2), kGyzwRepl2Fmt, alias2.c_str());
    if (!ReplaceRequired(script, kGyzwAnchor1, repl1, "dmg")) return false;
    if (!ReplaceRequired(script, kGyzwAnchor2, repl2, "inv")) return false;
    if (!ReplaceRequired(script, kGyzwAnchor3, kGyzwRepl3, "speed")) return false;
    if (!ReplaceRequired(script, kGyzwAnchor4, kGyzwRepl4, "logicstep")) return false;
    char prefix[4096];
    snprintf(prefix, sizeof(prefix), kGyzwPatchPrefixFmt,
             g_dmg.load() ? 1 : 0, g_inv.load() ? 1 : 0,
             g_speedLvl.load() > 1 ? 1 : 0, g_noAd.load() ? 1 : 0,
             g_speedLvl.load(), alias1.c_str());
    script.append("\n");
    script.append(prefix);
    out->swap(script);
    return true;
}

static bool AppFilesDir(char* out, size_t cap) {
    bool detach = false;
    JNIEnv* env = GetEnv(&detach);
    if (!env) return false;
    bool ok = false;
    do {
        jclass at = env->FindClass("android/app/ActivityThread");
        if (!at) { env->ExceptionClear(); break; }
        jmethodID cam = env->GetStaticMethodID(at, "currentApplication", "()Landroid/app/Application;");
        if (!cam) { env->ExceptionClear(); break; }
        jobject app = env->CallStaticObjectMethod(at, cam);
        if (!app) { env->ExceptionClear(); break; }
        jclass ctx = env->FindClass("android/content/Context");
        if (!ctx) { env->ExceptionClear(); break; }
        jmethodID gfd = env->GetMethodID(ctx, "getFilesDir", "()Ljava/io/File;");
        if (!gfd) { env->ExceptionClear(); break; }
        jobject f = env->CallObjectMethod(app, gfd);
        if (!f) { env->ExceptionClear(); break; }
        jclass fc = env->FindClass("java/io/File");
        jmethodID gap = env->GetMethodID(fc, "getAbsolutePath", "()Ljava/lang/String;");
        if (!gap) { env->ExceptionClear(); break; }
        jstring s = reinterpret_cast<jstring>(env->CallObjectMethod(f, gap));
        if (!s) { env->ExceptionClear(); break; }
        const char* c = env->GetStringUTFChars(s, nullptr);
        if (c) { snprintf(out, cap, "%s", c); env->ReleaseStringUTFChars(s, c); ok = true; }
        if (env->ExceptionCheck()) env->ExceptionClear();
    } while (false);
    if (detach) g_vm->DetachCurrentThread();
    return ok;
}

static void DumpBootJsOnce(const char* src, size_t size) {
    if (g_dumped.exchange(true)) return;
    char dir[512];
    if (!AppFilesDir(dir, sizeof(dir))) return;
    char path[640];
    snprintf(path, sizeof(path), "%s/gyzw_boot.js", dir);
    if (access(path, F_OK) == 0) return;
    FILE* fp = fopen(path, "wb");
    if (!fp) return;
    size_t w = fwrite(src, 1, size, fp);
    fclose(fp);
    GYZW_LOGI(GYZW_LOG " dump: wrote %s (%zu/%zu)", path, w, size);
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
    if (n < 1024 * 1024 || n > 48 * 1024 * 1024) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    if (MemHas(script, static_cast<size_t>(n), kGyzwPatchMarker)) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    if (!MemHas(script, static_cast<size_t>(n), kGyzwSign1) ||
        !MemHas(script, static_cast<size_t>(n), kGyzwSign2) ||
        !MemHas(script, static_cast<size_t>(n), kGyzwSign3)) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    DumpBootJsOnce(script, static_cast<size_t>(n));
    std::string patched;
    if (!BuildHotPatch(script, static_cast<size_t>(n), &patched)) {
        g_spliceDisabled.store(true);
        GYZW_LOGW(GYZW_LOG " splice disabled: anchor set incomplete");
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    int hit = g_spliceHits.fetch_add(1) + 1;
    GYZW_LOGI(GYZW_LOG " splice #%d len=%ld->%zu file=%s", hit, n, patched.size(), fileName ? fileName : "(null)");
    t_inEvalSplice = true;
    bool ok = orig_seEval(thiz, patched.c_str(), static_cast<long>(patched.size()), ret, fileName);
    t_inEvalSplice = false;
    if (!ok) { g_spliceDisabled.store(true); GYZW_LOGW(GYZW_LOG " splice eval failed — disabled"); }
    return ok;
}

static bool isLibraryLoaded() {
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, kGyzwLib)) { found = true; break; }
    }
    fclose(fp);
    return found;
}

static bool TryHookEvalString() {
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_seHooked.load()) return true;
    if (!isLibraryLoaded()) return false;
    void* sym = DobbySymbolResolver(kGyzwLib, kGyzwSeEvalSym);
    if (!sym) { GYZW_LOGW(GYZW_LOG " DobbySymbolResolver miss"); return false; }
    if (DobbyHook(sym, reinterpret_cast<dobby_dummy_func_t>(hooked_seEval),
                  reinterpret_cast<dobby_dummy_func_t*>(&orig_seEval)) != 0) {
        GYZW_LOGW(GYZW_LOG " DobbyHook fail @%p", sym);
        return false;
    }
    g_seHooked.store(true);
    GYZW_LOGI(GYZW_LOG " hooked se::evalString @%p", sym);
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
            GYZW_LOGI(GYZW_LOG " early hook ready iter=%d", i);
            return nullptr;
        }
        usleep(20 * 1000);
    }
    GYZW_LOGW(GYZW_LOG " early hook timeout");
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
            GYZW_LOGI(GYZW_LOG " early hook thread started");
        }
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_gyzw_GyzwHooks_nativeSync(JNIEnv* env, jclass cls,
                                                jint dmg, jint inv, jint speed, jint noad) {
    (void) env; (void) cls;
    g_dmg.store(dmg ? 1 : 0);
    g_inv.store(inv ? 1 : 0);
    int sp = speed < 1 ? 1 : (speed > 10 ? 10 : speed);
    g_speedLvl.store(sp);
    g_noAd.store(noad ? 1 : 0);
    if (g_ready.load()) SyncJsState();
    GYZW_LOGI(GYZW_LOG " state dmg=%d inv=%d speed=%d noad=%d", dmg ? 1 : 0, inv ? 1 : 0, sp, noad ? 1 : 0);
}
