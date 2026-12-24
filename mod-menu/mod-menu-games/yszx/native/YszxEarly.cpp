#include <jni.h>
#include <android/log.h>
#include "YsxzSecShell.h"
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    __android_log_print(ANDROID_LOG_INFO, "YszxEarly", "JNI_OnLoad");
    YsxzSecShell_Start();
    return JNI_VERSION_1_6;
}
