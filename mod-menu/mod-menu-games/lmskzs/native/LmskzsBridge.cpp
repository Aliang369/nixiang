#include <jni.h>
#include <android/log.h>
#include "LvmengMod.h"

#define LMSKZS_BRIDGE_TAG "StarryLvmeng"

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    __android_log_print(ANDROID_LOG_INFO, LMSKZS_BRIDGE_TAG, "[LMSKZS] hook so loaded (new mod-menu private hook)");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_lmskzs_LmskzsHooks_nativeSync(JNIEnv* env, jclass cls,
        jint hp, jint speed, jint dmg, jint skill, jint jump) {
    (void)env; (void)cls;
    Lvmeng_SetExternalState((int)hp, (int)speed, (int)dmg, skill != 0, jump != 0);
}
