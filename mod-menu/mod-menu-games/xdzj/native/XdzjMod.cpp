/* 现代战舰 0.112.0.120516670（官方原版 com.Shooter.ModernWarships）— xdzj 私有 native 入口。
 * libil2cpp.so SHA-256: 8e72bb4aecc55da98268629ba49ffc6e61ba1648883e25152fda1dbc2be702a1
 * 坐标系：RVA = ELF 虚拟地址 p_vaddr（首段 PT_LOAD p_vaddr=0，load_bias = libil2cpp.so 最低映射起点）。
 */
#include "XdzjMod.h"

#include <android/log.h>
#include <jni.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <unistd.h>

#define LOG_TAG "Xdzj"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "[Xdzj] " __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "[Xdzj] " __VA_ARGS__)

static std::atomic<bool> g_fastReload{false};
static std::atomic<bool> g_gameReady{false};
static std::atomic<bool> g_extStarted{false};

__attribute__((weak)) void XdzjExtOnIl2CppReady() {}
__attribute__((weak)) void XdzjExtOnToggle(int) {}

static bool IsLibraryLoaded(const char* lib) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, lib)) { found = true; break; }
    }
    fclose(fp);
    return found;
}

static uintptr_t Il2CppLoadBias() {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return 0;
    char line[512];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (!strstr(line, "libil2cpp.so")) continue;
        uintptr_t start = strtoull(line, nullptr, 16);
        if (start && (base == 0 || start < base)) base = start;
    }
    fclose(fp);
    return base;
}

void Xdzj_SetFastReload(bool enabled) {
    g_fastReload.store(enabled, std::memory_order_release);
    XdzjExtOnToggle(enabled ? 1 : 0);
}

bool Xdzj_GetFastReload() {
    return g_fastReload.load(std::memory_order_acquire);
}

static void* ExtThread(void*) {
    // 等 IL2CPP 与 Unity 库映射且运行时已稳定后再启动扩展（测试期由探针重载此方法做调用计数取证）。
    for (int i = 0; i < 240; i++) {
        if (IsLibraryLoaded("libil2cpp.so") && IsLibraryLoaded("libunity.so") && g_gameReady.load()) break;
        usleep(500000);
    }
    if (!IsLibraryLoaded("libil2cpp.so")) {
        for (int i = 0; i < 120 && !IsLibraryLoaded("libil2cpp.so"); i++) usleep(500000);
    }
    usleep(5000000);
    XdzjExtOnIl2CppReady();
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    LOGI("hook so loaded (xdzj=1)");
    if (!g_extStarted.exchange(true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, ExtThread, nullptr) == 0) pthread_detach(th);
        else LOGE("ext thread create failed");
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_xdzj_XdzjHooks_nativeGameReady(JNIEnv* env, jclass cls) {
    (void)env; (void)cls;
    g_gameReady.store(true, std::memory_order_release);
    LOGI("game activity resumed");
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_xdzj_XdzjHooks_nativeSync(JNIEnv* env, jclass cls, jint fastReload) {
    (void)env; (void)cls;
    static int prev = -1;
    int v = fastReload != 0 ? 1 : 0;
    Xdzj_SetFastReload(v != 0);
    if (v != prev) {
        prev = v;
        LOGI("sync fastReload=%d il2base=0x%llx", v, (unsigned long long)Il2CppLoadBias());
    }
}
