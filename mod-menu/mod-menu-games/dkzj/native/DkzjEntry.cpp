/* ================================================================
 *  DkzjEntry.cpp — 蛋壳战机 1.7.0 新 mod-menu 私有 native 入口
 *
 *  契约：等待 DxxUnityActivity resumed（DkzjHooks.nativeGameReady）→ 等 libil2cpp 映射 →
 *  Dkzj_TryInit 安装 10 个 hook + 3 个 aux；每 200ms 将 Java 状态写入 Dkzj_Tick。
 * ================================================================ */
#include "DkzjMod.h"

#include <atomic>
#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <android/log.h>

#define DKZJ_ENTRY_TAG "Dkzj"
#define DKZJ_ENTRY_LOGI(...) __android_log_print(ANDROID_LOG_INFO, DKZJ_ENTRY_TAG, __VA_ARGS__)

static std::atomic<int> g_attack{1};
static std::atomic<int> g_god{0};
static std::atomic<int> g_steal{0};
static std::atomic<int> g_noAds{0};
static std::atomic<bool> g_gameReady{false};

static void* DkzjEntryWorker(void* /*arg*/) {
    // 等官方游戏 Activity resumed，避免在隐私页/IL2CPP 未就绪时过早触碰。
    for (int i = 0; i < 7200 && !g_gameReady.load(); ++i) usleep(50000);
    if (!g_gameReady.load()) { DKZJ_ENTRY_LOGI("[dkzj] game activity not resumed; hook idle"); return nullptr; }
    sleep(3);
    bool inited = false;
    for (int i = 0; i < 180; i++) {
        if (Dkzj_TryInit(nullptr)) { inited = true; break; }
        usleep(2000000);
    }
    DKZJ_ENTRY_LOGI("[dkzj] entry init %s", inited ? "ok" : "failed");

    bool features[5] = {false, false, false, false, false};
    int values[5] = {1, 1, 1, 1, 1};
    while (true) {
        features[DKZJ_FEAT_GOD] = g_god.load() != 0;
        features[DKZJ_FEAT_STEAL_SKILL] = g_steal.load() != 0;
        features[DKZJ_FEAT_NO_ADS] = g_noAds.load() != 0;
        values[DKZJ_FEAT_ATTACK_MULT] = g_attack.load();
        Dkzj_Tick(features, values);
        usleep(200000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* /*vm*/, void* /*reserved*/) {
    pthread_t th;
    if (pthread_create(&th, nullptr, DkzjEntryWorker, nullptr) == 0) pthread_detach(th);
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_dkzj_DkzjHooks_nativeSync(JNIEnv* /*env*/, jclass /*cls*/,
                                               jint attack, jint god, jint steal, jint noAds) {
    if (attack < 1) attack = 1;
    if (attack > 100) attack = 100;
    g_attack.store(attack);
    g_god.store(god != 0 ? 1 : 0);
    g_steal.store(steal != 0 ? 1 : 0);
    g_noAds.store(noAds != 0 ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_dkzj_DkzjHooks_nativeGameReady(JNIEnv* /*env*/, jclass /*cls*/) {
    g_gameReady.store(true);
    DKZJ_ENTRY_LOGI("[dkzj] game activity resumed; waiting for IL2CPP runtime");
}
