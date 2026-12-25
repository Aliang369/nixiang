package com.starry.magic.hlsd;

import android.app.Application;
import android.content.Context;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.util.Log;

import com.starry.magic.guard.GuardBoot;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.lang.reflect.Method;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

import dalvik.system.DexClassLoader;

/** 从自身 APK 的 XGYX 签名块读取载荷；必须通过 GuardBoot（pin/Ed25519/哈希/宿主证书）校验才加载，失败 fail closed。 */
public final class HlsdPayloadLoader {
    private static final String TAG = "Hlsd";
    private static final String GAME_ID = "hlsd";
    private static final String HOOK_ENTRY = "libhlsd_hook.so";
    private static boolean sStarted;

    private HlsdPayloadLoader() { }

    public static synchronized void start(Context context) {
        if (sStarted) return;
        sStarted = true;
        try {
            doStart(context);
        } catch (Throwable t) {
            Log.e(TAG, "payload loader failed", t);
        }
    }

    private static Application getApplication(Context context) throws Exception {
        Context appCtx = context == null ? null : context.getApplicationContext();
        if (appCtx instanceof Application) return (Application) appCtx;
        Class<?> at = Class.forName("android.app.ActivityThread");
        Object app = at.getMethod("currentApplication").invoke(null);
        if (app instanceof Application) return (Application) app;
        throw new IllegalStateException("Application unavailable");
    }

    private static void doStart(Context context) throws Exception {
        Application app = getApplication(context);
        String apkPath = app.getApplicationInfo().sourceDir;
        Log.i(TAG, "payload: verify start sourceDir=" + apkPath);
        GuardBoot.Result res;
        try {
            res = GuardBoot.verifyAndParse(app, new GuardBoot.Config(GAME_ID, HOOK_ENTRY));
        } catch (Throwable t) {
            Log.e(TAG, "payload denied: " + t.getMessage());
            return;
        }
        Log.i(TAG, "payload: verified core=" + res.coreBuildId + " version=" + res.coreVersion + " wm=" + res.watermark);
        File dir = new File(app.getCodeCacheDir(), "hlsd");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("mkdirs failed: " + dir);
        File menuFile = new File(dir, "menu.apk");
        File hookFile = new File(dir, "libhlsd_hook.so");
        File metaFile = new File(dir, "meta.json");
        writeFile(menuFile, res.menuBytes);
        writeFile(hookFile, res.hookBytes);
        if (res.metaBytes != null) writeFile(metaFile, res.metaBytes);
        Log.i(TAG, "payload: extracted menu=" + res.menuBytes.length + " hook=" + res.hookBytes.length);
        System.load(hookFile.getAbsolutePath());
        Log.i(TAG, "payload: hook loaded");
        File dexDir = new File(dir, "dex");
        if (!dexDir.exists()) dexDir.mkdirs();
        DexClassLoader cl = new DexClassLoader(menuFile.getAbsolutePath(), dexDir.getAbsolutePath(),
                app.getApplicationInfo().nativeLibraryDir, app.getClassLoader());
        // 零增条目布局：APK 内不再放顶层 libstarryguard.so，从 menu.apk 内取出后绝对路径加载
        byte[] guardBytes = readZipEntry(res.menuBytes, "lib/arm64-v8a/libstarryguard.so");
        if (guardBytes == null || guardBytes.length == 0) throw new IOException("guard.so missing in menu.apk");
        File guardFile = new File(dir, "libstarryguard.so");
        writeFile(guardFile, guardBytes);
        Class<?> guardNative = Class.forName("com.starry.menu.host.guard.GuardNative", true, cl);
        guardNative.getMethod("loadFrom", String.class).invoke(null, guardFile.getAbsolutePath());
        Log.i(TAG, "payload: guard loaded");
        AssetManager am = AssetManager.class.getDeclaredConstructor().newInstance();
        Method addAssetPath = AssetManager.class.getDeclaredMethod("addAssetPath", String.class);
        addAssetPath.setAccessible(true);
        Object cookie = addAssetPath.invoke(am, menuFile.getAbsolutePath());
        int cookieInt = cookie instanceof Integer ? ((Integer) cookie).intValue() : 0;
        if (cookieInt == 0) throw new IllegalStateException("AssetManager.addAssetPath failed");
        Resources resObj = new Resources(am, app.getResources().getDisplayMetrics(), app.getResources().getConfiguration());
        int resId = resObj.getIdentifier("hlsd_app_name", "string", "com.starry.menu.hlsd.payload");
        String appName = resId != 0 ? String.valueOf(resObj.getText(resId)) : "<missing>";
        Log.i(TAG, "payload: resources loaded appName=" + appName);
        Context menuContext = new HlsdResourceContext(app, am, resObj);
        Class<?> overlay = Class.forName("com.starry.menu.host.HlsdOverlayHost", true, cl);
        Method init = overlay.getMethod("init", Application.class, Context.class);
        init.invoke(null, app, menuContext);
        Log.i(TAG, "payload: overlay init ok");
        // GuardBoot / GuardRuntime 已读完真实宿主证书：此时再装与斌哥同原理的运行时签名回灌
        try {
            HlsdSigSpoof.install(app, context);
        } catch (Throwable t) {
            Log.w(TAG, "sig spoof install failed", t);
        }
    }

    private static void writeFile(File f, byte[] data) throws IOException {
        FileOutputStream fos = new FileOutputStream(f);
        try { fos.write(data); fos.flush(); } finally { fos.close(); }
    }

    private static byte[] readZipEntry(byte[] zipBytes, String name) throws IOException {
        ZipInputStream zin = new ZipInputStream(new ByteArrayInputStream(zipBytes));
        try {
            ZipEntry e;
            while ((e = zin.getNextEntry()) != null) {
                if (name.equals(e.getName())) {
                    java.io.ByteArrayOutputStream bos = new java.io.ByteArrayOutputStream();
                    byte[] buf = new byte[8192];
                    int n;
                    while ((n = zin.read(buf)) > 0) bos.write(buf, 0, n);
                    return bos.toByteArray();
                }
            }
            return null;
        } finally {
            try { zin.close(); } catch (Throwable ignored) { }
        }
    }
}
