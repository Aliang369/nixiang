package com.starry.magic.gzlj;

import android.app.Application;
import android.content.Context;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.util.Log;

import com.starry.magic.guard.GuardBoot;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.lang.reflect.Method;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

import dalvik.system.DexClassLoader;

/** 从自身 APK 的 XGYX 签名块读取载荷（pin 也在签名块内）；必须通过 GuardBoot 校验才加载，失败 fail closed。 */
public final class GzljPayloadLoader {
    private static final String TAG = "Gzlj";
    private static final String GAME_ID = "gzlj";
    private static final String HOOK_ENTRY = "libgzlj_hook.so";
    private static boolean sStarted;
    private static Application sApp;
    private static Context sMenuContext;
    private static DexClassLoader sLoader;
    private static File sHookFile;
    private static File sGuardFile;

    private GzljPayloadLoader() { }

    public static synchronized void bootstrap(Context context) {
        if (sStarted) return;
        sStarted = true;
        try {
            if (isSecondaryProcess()) {
                Log.i(TAG, "payload: skip secondary process");
                return;
            }
            doBootstrap(context);
        } catch (Throwable t) {
            Log.e(TAG, "payload loader failed", t);
        }
    }

    public static synchronized void enter() {
        try {
            if (sMenuContext == null) return;
            Class<?> overlay = Class.forName("com.starry.menu.host.GzljOverlayHost", true, sLoader);
            Method init = overlay.getMethod("init", Application.class, Context.class);
            init.invoke(null, sApp, sMenuContext);
            Log.i(TAG, "payload: overlay init ok");
        } catch (Throwable t) {
            Log.e(TAG, "payload enter failed", t);
        }
    }

    private static boolean isSecondaryProcess() {
        FileInputStream fis = null;
        try {
            fis = new FileInputStream("/proc/self/cmdline");
            byte[] buf = new byte[256];
            int n = fis.read(buf);
            if (n <= 0) return false;
            String cmd = new String(buf, 0, n, "UTF-8");
            int z = cmd.indexOf('\0');
            if (z >= 0) cmd = cmd.substring(0, z);
            return cmd.indexOf(':') >= 0;
        } catch (Throwable t) {
            return false;
        } finally {
            try { if (fis != null) fis.close(); } catch (Throwable ignored) { }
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

    private static String deviceAbi() {
        String[] abis = android.os.Build.SUPPORTED_ABIS;
        if (abis != null) {
            for (String abi : abis) {
                if ("arm64-v8a".equals(abi) || "x86_64".equals(abi)) return abi;
            }
        }
        return "arm64-v8a";
    }

    private static void doBootstrap(Context context) throws Exception {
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
        File dir = new File(app.getCodeCacheDir(), "gzlj");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("mkdirs failed: " + dir);
        File menuFile = new File(dir, "menu.apk");
        File hookFile = new File(dir, "libgzlj_hook.so");
        File guardFile = new File(dir, "libstarryguard.so");
        File metaFile = new File(dir, "meta.json");
        writeFile(menuFile, res.menuBytes);
        writeFile(hookFile, res.hookBytes);
        String abi = deviceAbi();
        byte[] guardBytes = readZipEntry(res.menuBytes, "lib/" + abi + "/libstarryguard.so");
        if (guardBytes == null || guardBytes.length == 0) throw new IOException("guard.so missing in menu.apk");
        writeFile(guardFile, guardBytes);
        if (res.metaBytes != null) writeFile(metaFile, res.metaBytes);
        lockReadOnly(menuFile);
        lockReadOnly(hookFile);
        lockReadOnly(guardFile);
        if (res.metaBytes != null) lockReadOnly(metaFile);
        Log.i(TAG, "payload: extracted menu=" + res.menuBytes.length + " hook=" + res.hookBytes.length + " guard=" + guardBytes.length);
        System.load(hookFile.getAbsolutePath());
        Log.i(TAG, "payload: hook loaded");
        File dexDir = new File(dir, "dex");
        if (!dexDir.exists()) dexDir.mkdirs();
        DexClassLoader cl = new DexClassLoader(menuFile.getAbsolutePath(), dexDir.getAbsolutePath(),
                app.getApplicationInfo().nativeLibraryDir, GzljPayloadLoader.class.getClassLoader());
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
        int resId = resObj.getIdentifier("gzlj_app_name", "string", "com.starry.menu.gzlj.payload");
        String appName = resId != 0 ? String.valueOf(resObj.getText(resId)) : "<missing>";
        Log.i(TAG, "payload: resources loaded appName=" + appName);
        sApp = app;
        sMenuContext = new GzljResourceContext(app, am, resObj);
        sLoader = cl;
        sHookFile = hookFile;
        sGuardFile = guardFile;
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
                    while ((n = zin.read(buf)) > 0) bos.write(buf, 0, n);
                    return bos.toByteArray();
                }
            }
            return null;
        } finally { try { zin.close(); } catch (Throwable ignored) { } }
    }

    private static void lockReadOnly(File f) {
        try { f.setReadOnly(); } catch (Throwable ignored) { }
        try { android.system.Os.chmod(f.getAbsolutePath(), 0400); } catch (Throwable ignored) { }
    }

    private static void writeFile(File f, byte[] data) throws IOException {
        try { if (f.exists()) android.system.Os.chmod(f.getAbsolutePath(), 0600); } catch (Throwable ignored) { }
        FileOutputStream fos = new FileOutputStream(f);
        try { fos.write(data); fos.flush(); } finally { fos.close(); }
    }
}
