package com.starry.magic.jjdmsf;

import android.app.Application;
import android.content.Context;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.util.Log;

import com.starry.magic.guard.GuardBoot;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.lang.reflect.Method;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

import dalvik.system.DexClassLoader;

/** 从自身 APK 的 XGYX 签名块读取载荷；必须通过私有 GuardBoot（pin/Ed25519/哈希/宿主证书）校验才加载，失败 fail closed。 */
public final class JjdmsfPayloadLoader {
    private static final String TAG = "Jjdmsf";
    private static final String GAME_ID = "jjdm-sf";
    private static final String HOOK_ENTRY = "libjjdm_sf_hook.so";
    private static boolean sStarted;

    private JjdmsfPayloadLoader() { }

    public static synchronized void start(Context context) {
        if (sStarted) return;
        sStarted = true;
        try {
            doStart(context);
        } catch (Throwable t) {
            Log.e(TAG, "payload loader failed", t);
        }
    }

    private static String deviceAbi() {
        String[] abis = android.os.Build.SUPPORTED_ABIS;
        if (abis != null) {
            for (String abi : abis) {
                if ("arm64-v8a".equals(abi) || "x86_64".equals(abi)) return abi;
            }
        }
        return "arm64-v8a";
    }

    private static Application getApplication(Context context) throws Exception {
        Context appCtx = context == null ? null : context.getApplicationContext();
        if (appCtx instanceof Application) return (Application) appCtx;
        Class<?> at = Class.forName("android.app.ActivityThread");
        Object app = at.getMethod("currentApplication").invoke(null);
        if (app instanceof Application) return (Application) app;
        throw new IllegalStateException("Application unavailable");
    }

    private static byte[] readZipEntry(byte[] zipBytes, String name) throws IOException {
        ZipInputStream zin = new ZipInputStream(new ByteArrayInputStream(zipBytes));
        try {
            ZipEntry e;
            while ((e = zin.getNextEntry()) != null) {
                if (name.equals(e.getName())) {
                    ByteArrayOutputStream bos = new ByteArrayOutputStream();
                    byte[] buf = new byte[8192];
                    int n;
                    while ((n = zin.read(buf)) > 0) {
                        bos.write(buf, 0, n);
                        if (bos.size() > 16 * 1024 * 1024) throw new IOException("entry too large");
                    }
                    return bos.toByteArray();
                }
            }
            return null;
        } finally {
            try { zin.close(); } catch (Throwable ignored) { }
        }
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
        File dir = new File(app.getCodeCacheDir(), "jjdm-sf");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("mkdirs failed: " + dir);
        File menuFile = new File(dir, "menu.apk");
        String abi = deviceAbi();
        File hookFile = new File(dir, "libjjdm_sf_hook-" + abi + ".so");
        File guardFile = new File(dir, "libstarryguard-" + abi + ".so");
        File metaFile = new File(dir, "meta.json");
        if (menuFile.exists()) { menuFile.setWritable(true); menuFile.delete(); }
        writeFile(menuFile, res.menuBytes);
        if (!menuFile.setReadOnly()) throw new IOException("menu.apk setReadOnly failed");
        writeFile(hookFile, res.hookBytes);
        byte[] guardBytes = readZipEntry(res.menuBytes, "lib/" + abi + "/libstarryguard.so");
        if (guardBytes == null || guardBytes.length == 0) throw new IOException("guard.so missing in menu.apk for " + abi);
        writeFile(guardFile, guardBytes);
        if (res.metaBytes != null) writeFile(metaFile, res.metaBytes);
        Log.i(TAG, "payload: abi=" + abi + " extracted menu=" + res.menuBytes.length + " hook=" + res.hookBytes.length + " guard=" + guardBytes.length);
        System.load(hookFile.getAbsolutePath());
        Log.i(TAG, "payload: hook loaded");
        File dexDir = new File(dir, "dex");
        if (!dexDir.exists()) dexDir.mkdirs();
        DexClassLoader cl = new DexClassLoader(menuFile.getAbsolutePath(), dexDir.getAbsolutePath(),
                app.getApplicationInfo().nativeLibraryDir, app.getClassLoader());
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
        int resId = resObj.getIdentifier("jjdm_app_name", "string", "com.starry.menu.jjdmsf.payload");
        String appName = resId != 0 ? String.valueOf(resObj.getText(resId)) : "<missing>";
        Log.i(TAG, "payload: resources loaded appName=" + appName);
        Context menuContext = new JjdmsfResourceContext(app, am, resObj);
        Class<?> overlay = Class.forName("com.starry.menu.host.JjdmsfOverlayHost", true, cl);
        Method init = overlay.getMethod("init", Application.class, Context.class);
        init.invoke(null, app, menuContext);
        Log.i(TAG, "payload: overlay init ok");
    }

    private static void writeFile(File f, byte[] data) throws IOException {
        FileOutputStream fos = new FileOutputStream(f);
        try { fos.write(data); fos.flush(); } finally { fos.close(); }
    }
}
