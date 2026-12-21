package com.starry.menu.host.guard;

/** Native Guard 薄封装：核心清单/握手/请求签名/12 层缓存加解密/响应解密。 */
public final class GuardNative {
    private static boolean sLoaded;
    static {
        try {
            System.loadLibrary("starryguard");
            sLoaded = true;
        } catch (Throwable ignored) { }
    }

    private GuardNative() { }

    /** ACE 布局包没有顶层 lib/ 条目：由引导层解出 guard.so 到 code_cache 后按绝对路径加载。 */
    public static synchronized void loadFrom(String path) {
        if (sLoaded || path == null || path.isEmpty()) return;
        System.load(path);
        sLoaded = true;
    }

    public static native String nativeCoreBuildId();
    public static native String nativeCoreVersion();
    public static native String nativeWatermark();
    public static native boolean nativeVerifyCore();
    public static native String nativeSelfTest();
    public static native String nativeBeginHandshake(String challenge, String serverNonce, String deviceId, String installId, String hostCertSha256);
    public static native boolean nativeActivateSession(String sessionId);
    public static native String nativeSignRequest(String method, String path, String timestamp, String nonce, String bodySha256, String deviceId);
    public static native byte[] nativeEncryptCache(String scope, byte[] plaintext, String deviceId, String installSeedHex);
    public static native byte[] nativeDecryptCache(String scope, byte[] blob, String deviceId, String installSeedHex);
    public static native byte[] nativeDecryptResponse(String nonceHex, byte[] ciphertext, String tagHex);
}
