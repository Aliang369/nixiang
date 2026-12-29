package com.starry.magic.nhsy2dz;

import android.app.Application;
import android.content.Context;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.util.Log;

import com.starry.magic.guard.GuardBoot;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.lang.reflect.Method;

import dalvik.system.DexClassLoader;

/** 从自身 APK 的 XGYX 签名块读取载荷；必须通过 GuardBoot（pin/Ed25519/哈希/宿主证书）校验才加载，失败 fail closed。 */
public final class Nhsy2DzPayloadLoader {
    private static final String TAG = "Nhsy2Dz";
    private static final String GAME_ID = "nhsy2-dz";
    private static final String HOOK_ENTRY = "libnhsy2dz_hook.so";
    private static boolean sStarted;

    private Nhsy2DzPayloadLoader() { }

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
        File dir = new File(app.getCodeCacheDir(), "nhsy2-dz");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("mkdirs failed: " + dir);
        File menuFile = new File(dir, "menu.apk");
        File hookFile = new File(dir, "libnhsy2dz_hook.so");
        File metaFile = new File(dir, "meta.json");
        if (menuFile.exists()) { menuFile.setWritable(true); menuFile.delete(); }
        writeFile(menuFile, res.menuBytes);
        if (!menuFile.setReadOnly()) throw new IOException("menu.apk setReadOnly failed");   /* Android 14+ 禁止加载可写 dex 文件 */
        writeFile(hookFile, res.hookBytes);
        if (res.metaBytes != null) writeFile(metaFile, res.metaBytes);
        Log.i(TAG, "payload: extracted menu=" + res.menuBytes.length + " hook=" + res.hookBytes.length);
        System.load(hookFile.getAbsolutePath());
        Log.i(TAG, "payload: hook loaded");
        File dexDir = new File(dir, "dex");
        if (!dexDir.exists()) dexDir.mkdirs();
        DexClassLoader cl = new DexClassLoader(menuFile.getAbsolutePath(), dexDir.getAbsolutePath(),
                app.getApplicationInfo().nativeLibraryDir, app.getClassLoader());
        AssetManager am = AssetManager.class.getDeclaredConstructor().newInstance();
        Method addAssetPath = AssetManager.class.getDeclaredMethod("addAssetPath", String.class);
        addAssetPath.setAccessible(true);
        Object cookie = addAssetPath.invoke(am, menuFile.getAbsolutePath());
        int cookieInt = cookie instanceof Integer ? ((Integer) cookie).intValue() : 0;
        if (cookieInt == 0) throw new IllegalStateException("AssetManager.addAssetPath failed");
        Resources resObj = new Resources(am, app.getResources().getDisplayMetrics(), app.getResources().getConfiguration());
        int resId = resObj.getIdentifier("nhsy2dz_app_name", "string", "com.starry.menu.nhsy2dz.payload");
        String appName = resId != 0 ? String.valueOf(resObj.getText(resId)) : "<missing>";
        Log.i(TAG, "payload: resources loaded appName=" + appName);
        Context menuContext = new Nhsy2DzResourceContext(app, am, resObj);
        Class<?> overlay = Class.forName("com.starry.menu.host.Nhsy2DzOverlayHost", true, cl);
        Method init = overlay.getMethod("init", Application.class, Context.class);
        init.invoke(null, app, menuContext);
        Log.i(TAG, "payload: overlay init ok");
        /* 2026-12-22：旧框架由 SignatureKillerBootstrap.install(ctx) 触发 killer dex 的 <clinit>（替换 PackageInfo.CREATOR 回灌官方 DER）。
         * 必须放在 GuardBoot 校验之后：killer 生效后 PackageManager 读到的签名会变成官方 DER，Guard 的 host_cert 校验要的是真实宿主证书。 */
        try {
            Class.forName("bin.mt.signature.KillerApplication193");
            Log.i(TAG, "signature killer installed (bin.mt.signature.KillerApplication193)");
        } catch (Throwable t) {
            Log.i(TAG, "no signature killer dex (ignored): " + t);
        }
    }

    private static void writeFile(File f, byte[] data) throws IOException {
        FileOutputStream fos = new FileOutputStream(f);
        try { fos.write(data); fos.flush(); } finally { fos.close(); }
    }
}
