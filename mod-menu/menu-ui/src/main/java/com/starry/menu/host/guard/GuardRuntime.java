package com.starry.menu.host.guard;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;

import com.starry.menu.model.MenuManifestSnapshot;

import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import java.util.Locale;

/** Guard 运行时：初始化 native、安装随机因子、设备标识、会话状态与加解密入口。 */
public final class GuardRuntime {
    private static final String TAG = "StarryGuard";
    private static final String PREFS = "starlight_guard";
    private static final String KEY_INSTALL_ID = "install_id";
    private static final String KEY_INSTALL_SEED = "install_seed";
    private static final String KEY_INSTALL_SEED_WRAPPED = "install_seed_wrapped";
    private static final String ACCOUNT_PREFS = "starlight_account";
    private static final String KEY_DEVICE_ID = "device_id";
    private static final char[] HEX = "0123456789abcdef".toCharArray();

    private static boolean init;
    private static boolean available;
    private static String coreBuildId = "";
    private static String coreVersion = "";
    private static String watermark = "";
    private static String deviceId = "";
    private static String installId = "";
    private static String installSeed = "";
    private static String hostCertSha256 = "";
    private static String sessionId = "";

    private GuardRuntime() { }

    public static synchronized void init(Context context) {
        if (init) return;
        init = true;
        if (context == null) return;
        Context app = context.getApplicationContext();
        try {
            coreBuildId = GuardNative.nativeCoreBuildId();
            coreVersion = GuardNative.nativeCoreVersion();
            watermark = GuardNative.nativeWatermark();
            available = GuardNative.nativeVerifyCore();
            String self = GuardNative.nativeSelfTest();
            if (!"ok".equals(self)) {
                Log.e(TAG, "nativeSelfTest failed: " + self);
                available = false;
            }
        } catch (Throwable t) {
            Log.e(TAG, "guard native load failed", t);
            available = false;
            return;
        }
        hostCertSha256 = computeHostCertSha256(app);
        SharedPreferences guardPrefs = app.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        SharedPreferences accountPrefs = app.getSharedPreferences(ACCOUNT_PREFS, Context.MODE_PRIVATE);
        installId = guardPrefs.getString(KEY_INSTALL_ID, "");
        if (installId == null || installId.length() < 8) {
            installId = "inst_" + randomHex(12);
            guardPrefs.edit().putString(KEY_INSTALL_ID, installId).commit();
        }
        installSeed = loadInstallSeed(app, guardPrefs);
        String ssaidId = computeSsaidDeviceId(app);
        if (isValidDeviceId(ssaidId)) {
            deviceId = ssaidId;
        } else {
            deviceId = accountPrefs.getString(KEY_DEVICE_ID, "");
            if (!isValidDeviceId(deviceId)) deviceId = "dev_" + randomHex(20);
        }
        accountPrefs.edit().putString(KEY_DEVICE_ID, deviceId).commit();
    }

    private static boolean isHex64(String s) {
        if (s == null || s.length() != 64) return false;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return true;
    }

    private static String loadInstallSeed(Context app, SharedPreferences prefs) {
        if (GuardInstallKey.supported()) {
            try {
                String wrapped = prefs.getString(KEY_INSTALL_SEED_WRAPPED, "");
                if (wrapped != null && !wrapped.isEmpty()) {
                    String unwrapped = GuardInstallKey.unwrap(wrapped);
                    if (isHex64(unwrapped)) return unwrapped;
                }
            } catch (Throwable t) {
                Log.w(TAG, "keystore unwrap failed, regenerate install seed", t);
            }
        }
        String plain = prefs.getString(KEY_INSTALL_SEED, "");
        if (!isHex64(plain)) plain = randomHex(32);
        if (GuardInstallKey.supported()) {
            try {
                String wrapped = GuardInstallKey.wrap(plain);
                prefs.edit().putString(KEY_INSTALL_SEED_WRAPPED, wrapped).remove(KEY_INSTALL_SEED).commit();
                return plain;
            } catch (Throwable t) {
                Log.w(TAG, "keystore wrap failed, fallback private seed", t);
            }
        }
        prefs.edit().putString(KEY_INSTALL_SEED, plain).commit();
        return plain;
    }

    private static String computeHostCertSha256(Context context) {
        try {
            PackageManager pm = context.getPackageManager();
            String pkg = context.getPackageName();
            Signature[] sigs;
            if (Build.VERSION.SDK_INT >= 28) {
                PackageInfo info = pm.getPackageInfo(pkg, PackageManager.GET_SIGNING_CERTIFICATES);
                sigs = info.signingInfo == null ? null : info.signingInfo.getApkContentsSigners();
            } else {
                PackageInfo info = pm.getPackageInfo(pkg, PackageManager.GET_SIGNATURES);
                sigs = info.signatures;
            }
            if (sigs == null || sigs.length == 0 || sigs[0] == null) return "";
            byte[] digest = java.security.MessageDigest.getInstance("SHA-256").digest(sigs[0].toByteArray());
            StringBuilder sb = new StringBuilder(64);
            for (byte x : digest) { int v = x & 0xff; sb.append(HEX[v >>> 4]).append(HEX[v & 15]); }
            return sb.toString();
        } catch (Throwable t) {
            Log.e(TAG, "host cert digest failed", t);
            return "";
        }
    }

    private static String randomHex(int bytes) {
        byte[] b = new byte[bytes];
        new SecureRandom().nextBytes(b);
        StringBuilder sb = new StringBuilder(bytes * 2);
        for (byte x : b) { int v = x & 0xff; sb.append(HEX[v >>> 4]).append(HEX[v & 15]); }
        return sb.toString();
    }

    private static String computeSsaidDeviceId(Context context) {
        try {
            String raw = Settings.Secure.getString(context.getContentResolver(), Settings.Secure.ANDROID_ID);
            String ssaid = raw == null ? "" : raw.trim().toLowerCase(Locale.US);
            if (!isUsableSsaid(ssaid)) return null;
            String hash = MenuManifestSnapshot.sha256Hex("ver=v5|ssaid=" + ssaid);
            if (hash.length() < 32) return null;
            return "dev_" + hash.substring(0, 32);
        } catch (Throwable t) {
            return null;
        }
    }

    private static boolean isUsableSsaid(String value) {
        if (value.length() != 16) return false;
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return !"9774d56d682e549c".equals(value) && !"0000000000000000".equals(value);
    }

    private static boolean isValidDeviceId(String id) {
        if (id == null) return false;
        if (id.length() != 36 && id.length() != 44) return false;
        if (!id.startsWith("dev_")) return false;
        for (int i = 4; i < id.length(); i++) {
            char c = id.charAt(i);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return true;
    }

    public static boolean isAvailable() { return available; }
    public static String coreBuildId() { return coreBuildId; }
    public static String coreVersion() { return coreVersion; }
    public static String watermark() { return watermark; }
    public static String deviceId() { return deviceId; }
    public static String installId() { return installId; }
    public static String installSeed() { return installSeed; }
    public static String hostCertSha256() { return hostCertSha256; }
    public static String sessionId() { return sessionId; }

    public static synchronized String beginHandshake(String challenge, String serverNonce) {
        if (!available) return "";
        try {
            return GuardNative.nativeBeginHandshake(challenge, serverNonce, deviceId, installId, hostCertSha256);
        } catch (Throwable t) {
            Log.e(TAG, "beginHandshake failed", t);
            return "";
        }
    }

    public static synchronized boolean activateSession(String id) {
        if (!available || id == null || id.isEmpty()) return false;
        try {
            boolean ok = GuardNative.nativeActivateSession(id);
            if (ok) sessionId = id;
            return ok;
        } catch (Throwable t) {
            Log.e(TAG, "activateSession failed", t);
            return false;
        }
    }

    public static String signRequest(String method, String path, String timestamp, String nonce, String bodySha256) {
        if (!available) return "";
        try {
            return GuardNative.nativeSignRequest(method, path, timestamp, nonce, bodySha256, deviceId);
        } catch (Throwable t) {
            return "";
        }
    }

    public static String coreHeader() { return coreBuildId; }

    public static byte[] encryptCache(String scope, byte[] plaintext) {
        if (!available) return null;
        try {
            return GuardNative.nativeEncryptCache(scope, plaintext, deviceId, installSeed);
        } catch (Throwable t) {
            Log.e(TAG, "encryptCache failed", t);
            return null;
        }
    }

    public static byte[] decryptCache(String scope, byte[] blob) {
        if (!available) return null;
        try {
            return GuardNative.nativeDecryptCache(scope, blob, deviceId, installSeed);
        } catch (Throwable t) {
            Log.e(TAG, "decryptCache failed", t);
            return null;
        }
    }

    public static byte[] decryptResponse(String nonceHex, byte[] ct, String tagHex) {
        if (!available) return null;
        try {
            return GuardNative.nativeDecryptResponse(nonceHex, ct, tagHex);
        } catch (Throwable t) {
            Log.e(TAG, "decryptResponse failed", t);
            return null;
        }
    }

    public static String sha256Hex(String text) {
        return MenuManifestSnapshot.sha256Hex(text == null ? "" : text);
    }

    public static byte[] utf8(String s) { return s == null ? new byte[0] : s.getBytes(StandardCharsets.UTF_8); }
    public static String fromUtf8(byte[] b) { return b == null ? "" : new String(b, StandardCharsets.UTF_8); }
}
