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
#include "YszxPatchJs.h"
#include "YsxzExitTrace.h"

#define YSZX_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Yszx", __VA_ARGS__)
#define YSZX_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "Yszx", __VA_ARGS__)

static const char* kYszxLib = "libcocos2djs.so";
static const char* kYszxSeEvalSym = "_ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_";
static std::mutex g_hookMutex;
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_seHooked{false};
static std::atomic<bool> g_spliceDisabled{false};
static std::atomic<int> g_spliceHits{0};
static std::atomic<int> g_damage{1}, g_move{1}, g_bspeed{1};
static std::atomic<int> g_kill{0}, g_inv{0}, g_skill{0}, g_auto{0}, g_gold{0}, g_repeat{0}, g_sell{0}, g_deco{0};
static thread_local bool t_inEvalSplice = false;

static bool MemHas(const char* data, size_t size, const char* needle) {
    if (!data || !needle || !*needle) return false;
    return memmem(data, size, needle, strlen(needle)) != nullptr;
}
static bool FindBytes(const char* buf, size_t len, const char* needle) { return MemHas(buf, len, needle); }

static bool IsTargetBundle(const char* fileName) {
    return fileName && (strstr(fileName, "assets/battleLogic/index.") || strstr(fileName, "assets/game/index.") || strstr(fileName, "assets/main/index."));
}

static bool PatchRegistryCall(std::string* src) {
    const std::string begin = "\n}({\n";
    const std::string beginNew = "\n}(window.__starry_capture({\n";
    const std::string end = "\n}, {}, [";
    const std::string endNew = "\n}), {}, [";
    const size_t p = src->find(begin);
    if (p == std::string::npos) return false;
    src->replace(p, begin.size(), beginNew);
    const size_t q = src->find(end, p + beginNew.size());
    if (q == std::string::npos) return false;
    src->replace(q, end.size(), endNew);
    return true;
}

typedef bool (*SeEvalString_t)(void* thiz, const char* script, long length, void* ret, const char* fileName);
static SeEvalString_t orig_seEval = nullptr;

static bool hooked_seEval(void* thiz, const char* script, long length, void* ret, const char* fileName) {
    if (!orig_seEval) return false;
    if (!script || t_inEvalSplice || g_spliceDisabled.load()) return orig_seEval(thiz, script, length, ret, fileName);
    long n = length;
    if (n < 0) n = static_cast<long>(strlen(script));
    if (n < 200L * 1024L || n > 64L * 1024L * 1024L) return orig_seEval(thiz, script, length, ret, fileName);
    if (MemHas(script, static_cast<size_t>(n), "starry_ysxz_v1")) return orig_seEval(thiz, script, length, ret, fileName);
    const bool byName = IsTargetBundle(fileName);
    static std::atomic<int> s_probe{0};
    const int probeN = ++s_probe;
    const bool hasAtk = FindBytes(script, static_cast<size_t>(n), "atkEntity");
    if (probeN <= 24) {
        YSZX_LOGI("[Yszx] evalString probe #%d len=%ld file=%s name=%d atk=%d", probeN, n, fileName ? fileName : "(null)", byName ? 1 : 0, hasAtk ? 1 : 0);
    }
    const bool byBody = FindBytes(script, static_cast<size_t>(n), "window.__require") && hasAtk && FindBytes(script, static_cast<size_t>(n), "maxApDefRate");
    if (!byName && !byBody) return orig_seEval(thiz, script, length, ret, fileName);
    if (!FindBytes(script, static_cast<size_t>(n), "window.__require") || (!FindBytes(script, static_cast<size_t>(n), "maxApDefRate") && !FindBytes(script, static_cast<size_t>(n), "AUTO_BATTLE"))) {
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    const std::string patchJs(kYszxPatchJs, strlen(kYszxPatchJs));
    if (patchJs.empty()) return orig_seEval(thiz, script, length, ret, fileName);
    std::string patched;
    try {
        std::string source(script, static_cast<size_t>(n));
        if (!PatchRegistryCall(&source)) {
            YSZX_LOGW("[Yszx] registry call pattern missing file=%s", fileName ? fileName : "(null)");
            return orig_seEval(thiz, script, length, ret, fileName);
        }
        patched.reserve(source.size() + patchJs.size() + 64);
        patched.assign(patchJs);
        patched += "\n";
        patched += source;
    } catch (...) {
        YSZX_LOGW("[Yszx] patch build exception");
        return orig_seEval(thiz, script, length, ret, fileName);
    }
    int hits = ++g_spliceHits;
    YSZX_LOGI("[Yszx] logic splice #%d len %ld->%zu file=%s", hits, n, patched.size(), fileName ? fileName : "(null)");
    t_inEvalSplice = true;
    bool ok = orig_seEval(thiz, patched.c_str(), static_cast<long>(patched.size()), ret, fileName);
    t_inEvalSplice = false;
    if (!ok) { g_spliceDisabled.store(true); YSZX_LOGW("[Yszx] splice eval failed - disabled"); }
    return ok;
}

static bool isLibraryLoaded() {
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512]; bool found = false;
    while (fgets(line, sizeof(line), fp)) { if (strstr(line, kYszxLib)) { found = true; break; } }
    fclose(fp); return found;
}

static bool TryHookEvalString() {
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_seHooked.load()) return true;
    if (!isLibraryLoaded()) return false;
    void* sym = DobbySymbolResolver(kYszxLib, kYszxSeEvalSym);
    if (!sym) { YSZX_LOGW("[Yszx] DobbySymbolResolver miss"); return false; }
    if (DobbyHook(sym, reinterpret_cast<dobby_dummy_func_t>(hooked_seEval), reinterpret_cast<dobby_dummy_func_t*>(&orig_seEval)) != 0) {
        YSZX_LOGW("[Yszx] DobbyHook fail @%p", sym); return false;
    }
    g_seHooked.store(true);
    YSZX_LOGI("[Yszx] hooked se::evalString @%p", sym);
    return true;
}

static void* EarlyHookThread(void* arg) {
    (void)arg;
    for (int i = 0; i < 3000; i++) {
        if (isLibraryLoaded() && TryHookEvalString()) { g_ready.store(true); YSZX_LOGI("[Yszx] early hook ready iter=%d", i); return nullptr; }
        usleep(20 * 1000);
    }
    YSZX_LOGW("[Yszx] early hook timeout");
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)reserved;
    YsxzExitTrace_Start(vm);
    static std::atomic<bool> started{false};
    bool expect = false;
    if (started.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, EarlyHookThread, nullptr) == 0) { pthread_detach(th); YSZX_LOGI("[Yszx] early hook thread started"); }
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_yszx_YszxHooks_nativeSync(JNIEnv* env, jclass cls, jint damage, jint kill, jint inv, jint skill, jint move, jint bspeed, jint autoBattle, jint gold, jint repeat, jint sell, jint deco) {
    (void)env; (void)cls;
    g_damage.store(damage < 1 ? 1 : (damage > 50 ? 50 : damage));
    g_move.store(move < 1 ? 1 : (move > 10 ? 10 : move));
    g_bspeed.store(bspeed < 1 ? 1 : (bspeed > 5 ? 5 : bspeed));
    g_kill.store(kill ? 1 : 0); g_inv.store(inv ? 1 : 0); g_skill.store(skill ? 1 : 0);
    g_auto.store(autoBattle ? 1 : 0); g_gold.store(gold ? 1 : 0); g_repeat.store(repeat ? 1 : 0); g_sell.store(sell ? 1 : 0); g_deco.store(deco ? 1 : 0);
    YSZX_LOGI("[Yszx] state damage=%d kill=%d inv=%d skill=%d move=%d bspeed=%d auto=%d gold=%d repeat=%d sell=%d deco=%d",
        g_damage.load(), g_kill.load(), g_inv.load(), g_skill.load(), g_move.load(), g_bspeed.load(), g_auto.load(), g_gold.load(), g_repeat.load(), g_sell.load(), g_deco.load());
}
