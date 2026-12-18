package com.starry.menu.host.guard;

/** Native Guard 薄封装：核心清单/握手/请求签名/12 层缓存加解密/响应解密。 */
public final class GuardNative {
    static {
        System.loadLibrary("starryguard");
    }

    private GuardNative() { }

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
