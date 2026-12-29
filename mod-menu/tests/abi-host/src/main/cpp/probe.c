#include <jni.h>

#if defined(__aarch64__)
#define PROBE_ARCH "arm64-v8a"
#elif defined(__x86_64__)
#define PROBE_ARCH "x86_64"
#else
#error Unexpected test ABI
#endif

JNIEXPORT jstring JNICALL
Java_org_example_abihost_MainActivity_compiledAbi(JNIEnv *env, jclass owner) {
    (void)owner;
    return (*env)->NewStringUTF(env, PROBE_ARCH);
}
