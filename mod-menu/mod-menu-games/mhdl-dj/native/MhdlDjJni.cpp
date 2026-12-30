// 蛮荒大陆私有 JNI 状态桥：仅同步无限泰拉与无限神月盲盒。
// 所有 Mono API 调用都在 Android/Unity 主线程的 JNI tick 中执行，不自建 pthread 抢 Mono 初始化。
#include "MhdlDjMod.h"
#include "Includes/Logger.h"
#include <atomic>
#include <jni.h>

static std::atomic<int> g_tera{0};
static std::atomic<int> g_box{0};

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    (void)vm;
    LOGI("[mhdldj] hook so loaded (JNI_OnLoad)");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_mhdldj_MhdlDjHooks_nativeSync(JNIEnv*, jclass, jint tera, jint box) {
    g_tera.store(tera ? 1 : 0, std::memory_order_relaxed);
    g_box.store(box ? 1 : 0, std::memory_order_relaxed);
    bool features[3] = {false, tera != 0, box != 0};
    MhdlDj_Tick(features, nullptr);
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_mhdldj_MhdlDjHooks_nativeTick(JNIEnv*, jclass) {
    const bool tera = g_tera.load(std::memory_order_relaxed) != 0;
    const bool box = g_box.load(std::memory_order_relaxed) != 0;
    bool features[3] = {false, tera, box};
    MhdlDj_Tick(features, nullptr);
}
