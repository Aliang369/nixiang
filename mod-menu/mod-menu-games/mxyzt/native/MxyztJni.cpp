// 冒险与征途新菜单私有 native 入口：JNI 状态同步 + 200ms 后台 tick（替代旧菜单 ModBridge 的周期回调）。
#include "MxytzMod.h"
#include "Includes/Logger.h"
#include <atomic>
#include <jni.h>
#include <pthread.h>
#include <unistd.h>

static std::atomic<int> g_syncKill{0};
static std::atomic<int> g_syncInv{0};
static std::atomic<int> g_syncFan{1};
static std::atomic<int> g_syncNoAd{0};
static std::atomic<bool> g_threadStarted{false};

static void* Mxyzt_TickThread(void*) {
    for (;;) {
        usleep(200000);
        bool kill = g_syncKill.load(std::memory_order_relaxed) != 0;
        bool inv = g_syncInv.load(std::memory_order_relaxed) != 0;
        int fan = g_syncFan.load(std::memory_order_relaxed);
        if (fan < 1) fan = 1;
        if (fan > 5) fan = 5;
        bool noad = g_syncNoAd.load(std::memory_order_relaxed) != 0;
        bool features[MXYTZ_FEAT_COUNT] = {false, kill, inv, fan > 1, noad};
        int values[MXYTZ_FEAT_COUNT] = {0, 0, 0, fan, 0};
        Mxytz_Tick(features, values);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    LOGI("[mxyzt] hook so loaded (JNI_OnLoad)");
    bool expected = false;
    if (g_threadStarted.compare_exchange_strong(expected, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, Mxyzt_TickThread, nullptr) == 0) pthread_detach(th);
        else LOGE("[mxyzt] tick thread create failed");
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_mxyzt_MxyztHooks_nativeSync(JNIEnv* env, jclass cls, jint kill, jint inv, jint fan, jint noad) {
    (void)env; (void)cls;
    int k = kill ? 1 : 0;
    int iv = inv ? 1 : 0;
    int f = fan; if (f < 1) f = 1; if (f > 5) f = 5;
    int na = noad ? 1 : 0;
    g_syncKill.store(k, std::memory_order_relaxed);
    g_syncInv.store(iv, std::memory_order_relaxed);
    g_syncFan.store(f, std::memory_order_relaxed);
    g_syncNoAd.store(na, std::memory_order_relaxed);
    static int prevK = -1, prevI = -1, prevF = -1, prevSkillOn = -1, prevN = -1;
    if (k != prevK) { prevK = k; Mxytz_OnFeatureChanged(MXYTZ_FEAT_KILL_MOB, k != 0); }
    if (iv != prevI) { prevI = iv; Mxytz_OnFeatureChanged(MXYTZ_FEAT_INVINCIBLE, iv != 0); }
    if (f != prevF) { prevF = f; Mxytz_OnValueChanged(MXYTZ_FEAT_SKILL_DMG, f); }
    int skillOn = f > 1 ? 1 : 0;
    if (skillOn != prevSkillOn) { prevSkillOn = skillOn; Mxytz_OnFeatureChanged(MXYTZ_FEAT_SKILL_DMG, skillOn != 0); }
    if (na != prevN) { prevN = na; Mxytz_OnFeatureChanged(MXYTZ_FEAT_NO_AD, na != 0); }
    LOGI("[mxyzt] sync kill=%d inv=%d fanout=%d noAd=%d", k, iv, f, na);
}