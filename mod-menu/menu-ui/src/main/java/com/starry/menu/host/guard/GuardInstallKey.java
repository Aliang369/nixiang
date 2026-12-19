package com.starry.menu.host.guard;

import android.content.Context;
import android.os.Build;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/** API 23+ AndroidKeyStore AES-GCM 包装 install_seed；仅在高版本加载，避免低版本类校验问题。 */
final class GuardInstallKey {
    private static final String KS_ALIAS = "starry_guard_install";
    private static final String DEFAULT_PROVIDER = "AndroidKeyStore";

    private GuardInstallKey() { }

    static boolean supported() {
        return Build.VERSION.SDK_INT >= 23;
    }

    private static SecretKey key() throws Exception {
        KeyStore ks = KeyStore.getInstance(DEFAULT_PROVIDER);
        ks.load(null);
        if (ks.containsAlias(KS_ALIAS)) return (SecretKey) ks.getKey(KS_ALIAS, null);
        KeyGenerator kg = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, DEFAULT_PROVIDER);
        kg.init(new KeyGenParameterSpec.Builder(KS_ALIAS,
                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build());
        return kg.generateKey();
    }

    static String wrap(String plain) throws Exception {
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.ENCRYPT_MODE, key());
        byte[] iv = c.getIV();
        byte[] ct = c.doFinal(plain.getBytes(StandardCharsets.UTF_8));
        byte[] packed = ByteBuffer.allocate(1 + iv.length + ct.length).put((byte) iv.length).put(iv).put(ct).array();
        return Base64.encodeToString(packed, Base64.NO_WRAP);
    }

    static String unwrap(String wrapped) throws Exception {
        byte[] packed = Base64.decode(wrapped, Base64.NO_WRAP);
        if (packed.length < 3) throw new IllegalArgumentException("bad wrapped seed");
        int ivLen = packed[0] & 0xff;
        if (ivLen <= 0 || 1 + ivLen >= packed.length) throw new IllegalArgumentException("bad iv");
        byte[] iv = new byte[ivLen];
        System.arraycopy(packed, 1, iv, 0, ivLen);
        byte[] ct = new byte[packed.length - 1 - ivLen];
        System.arraycopy(packed, 1 + ivLen, ct, 0, ct.length);
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(128, iv));
        return new String(c.doFinal(ct), StandardCharsets.UTF_8);
    }
}
