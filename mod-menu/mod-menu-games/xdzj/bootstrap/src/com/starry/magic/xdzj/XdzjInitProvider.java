package com.starry.magic.xdzj;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.content.pm.SigningInfo;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.util.Log;

import java.security.MessageDigest;

/** 启动入口：先挂进程内签名回灌（B 轨结果类校验兼容），再拉起签名块载荷，不替换官方 Application。 */
public final class XdzjInitProvider extends ContentProvider {
    private static final String TAG = "Xdzj";
    private static final String KILLER_CLS = "bin.mt.signature.KillerApplication193";

    @Override
    public boolean onCreate() {
        Context ctx = getContext();
        installKillerSignatureCompat(ctx);
        try {
            XdzjPayloadLoader.start(ctx);
        } catch (Throwable t) {
            Log.e(TAG, "provider start failed", t);
        }
        return true;
    }

    @SuppressWarnings("deprecation")
    private void installKillerSignatureCompat(Context ctx) {
        try {
            Class.forName(KILLER_CLS, true, XdzjInitProvider.class.getClassLoader());
            Log.i(TAG, "killer mounted: CREATOR replaced for pkg");
            if (ctx == null) return;
            PackageManager pm = ctx.getPackageManager();
            String pkg = ctx.getPackageName();
            PackageInfo pi1 = pm.getPackageInfo(pkg, PackageManager.GET_SIGNATURES);
            if (pi1 != null && pi1.signatures != null && pi1.signatures.length > 0) {
                Log.i(TAG, "selfcheck GET_SIGNATURES sha256=" + sha256Hex(pi1.signatures[0].toByteArray()));
            } else {
                Log.w(TAG, "selfcheck GET_SIGNATURES empty");
            }
            if (Build.VERSION.SDK_INT >= 28) {
                PackageInfo pi2 = pm.getPackageInfo(pkg, 0x08000000);
                SigningInfo si = pi2 != null ? pi2.signingInfo : null;
                if (si != null) {
                    Signature[] a = si.getApkContentsSigners();
                    if (a != null && a.length > 0) {
                        Log.i(TAG, "selfcheck getApkContentsSigners sha256=" + sha256Hex(a[0].toByteArray()));
                    }
                    Signature[] h = si.getSigningCertificateHistory();
                    if (h != null && h.length > 0) {
                        Log.i(TAG, "selfcheck getSigningCertificateHistory sha256=" + sha256Hex(h[0].toByteArray()));
                    }
                } else {
                    Log.w(TAG, "selfcheck signingInfo null");
                }
            }
        } catch (Throwable t) {
            Log.e(TAG, "killer mount/selfcheck failed: " + t);
        }
    }

    private static String sha256Hex(byte[] data) throws Exception {
        byte[] dig = MessageDigest.getInstance("SHA-256").digest(data);
        StringBuilder sb = new StringBuilder(dig.length * 2);
        for (byte b : dig) sb.append(String.format("%02x", b & 0xff));
        return sb.toString();
    }

    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) { return null; }
    @Override public String getType(Uri uri) { return null; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String selection, String[] selectionArgs) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) { return 0; }
}
