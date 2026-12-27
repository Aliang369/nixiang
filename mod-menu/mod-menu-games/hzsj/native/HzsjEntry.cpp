/* ================================================================
 *  HzsjEntry.cpp — 魂坠深境 (com.chillyroom.containerofsoul.yw) 新 mod-menu 私有 native 入口
 *
 *  契约（对齐旧菜单 HzsjEntry.cpp 的 ModEntry 参数）：
 *    waitLib = "libil2cpp.so" · initDelay 3s · initRetry 180 × 2s · tick 200ms
 *  六项开关由 Java 桥 com.starry.magic.hzsj.HzsjHooks.nativeSync 写入；
 *  后台线程按 tick 节拍调 Hzsj_Tick(features)。
 * ================================================================ */
#include "HzsjMod.h"

#include <atomic>
#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <android/log.h>

#define HZSJ_ENTRY_TAG "Hzsj"
#define HZSJ_ENTRY_LOGI(...) __android_log_print(ANDROID_LOG_INFO, HZSJ_ENTRY_TAG, __VA_ARGS__)

// 下标 = featNum（HZSJ_FEAT_SECKILL=1 .. HZSJ_FEAT_AUTO_WIN=7）
static std::atomic<int> g_feat[8];

static const int kInitDelaySec = 3;
static const int kInitRetryMax = 180;
static const int kInitRetryIntervalUsec = 2000000; // 2s
static const int kTickIntervalUsec = 200000;       // 200ms（与旧 ModEntry tickIntervalMs 一致）

static void* HzsjEntryWorker(void* /*arg*/) {
    sleep(kInitDelaySec);
    bool inited = false;
    for (int i = 0; i < kInitRetryMax; i++) {
        if (Hzsj_TryInit()) { inited = true; break; }
        usleep(kInitRetryIntervalUsec);
    }
    HZSJ_ENTRY_LOGI("[Hzsj] entry init %s after retries", inited ? "ok" : "failed");

    bool features[8] = {false};
    while (true) {
        for (int i = 0; i < 8; i++) features[i] = g_feat[i].load() != 0;
        Hzsj_Tick(features);
        usleep(kTickIntervalUsec);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* /*vm*/, void* /*reserved*/) {
    pthread_t th;
    if (pthread_create(&th, nullptr, HzsjEntryWorker, nullptr) == 0) pthread_detach(th);
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_hzsj_HzsjHooks_nativeSync(JNIEnv* /*env*/, jclass /*cls*/,
                                               jint seckill, jint invincible, jint infCard,
                                               jint infCoin, jint infCrystal, jint autoWin) {
    g_feat[HZSJ_FEAT_SECKILL].store(seckill ? 1 : 0);
    g_feat[HZSJ_FEAT_INVINCIBLE].store(invincible ? 1 : 0);
    g_feat[HZSJ_FEAT_INF_CARD].store(infCard ? 1 : 0);
    g_feat[HZSJ_FEAT_INF_COIN].store(infCoin ? 1 : 0);
    g_feat[HZSJ_FEAT_INF_CRYSTAL].store(infCrystal ? 1 : 0);
    g_feat[HZSJ_FEAT_AUTO_WIN].store(autoWin ? 1 : 0);
}
