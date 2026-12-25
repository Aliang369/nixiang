// ============================================================================
// 火力苏打 1.42.2327580 (com.xd.t3game) — 星光版私有 native hook（阶段 2 进行中）
// 抓点：10_docs/火力苏打/火力苏打_1.42.2327580_斌哥抓点.md（23 处 Dobby 桩）
// 说明：本文件当前为骨架（状态桥已接好，handler 1:1 移植尚未完成，未安装任何 hook）。
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <atomic>
#include <cstdint>

#define LOG_TAG "Hlsd"
#define TPL_LOG "[Hlsd]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {

std::atomic<int> g_part{0};   // 0 关 / 1 胸 / 2 腹 / 3 腰胯 / 4 腿 / 5 随机
std::atomic<int> g_esp{0};    // 0 关 / 1 开
std::atomic<bool> g_ready{false};

} // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    LOGI(TPL_LOG " hook so loaded (skeleton; hook port pending)");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_hlsd_HlsdHooks_nativeSync(JNIEnv* env, jclass cls, jint part, jint esp) {
    (void)env; (void)cls;
    int p = (int)part; if (p < 0) p = 0; if (p > 5) p = 5;
    g_part.store(p);
    g_esp.store(esp != 0 ? 1 : 0);
    LOGI(TPL_LOG " state part=%d esp=%d", p, esp != 0 ? 1 : 0);
}
