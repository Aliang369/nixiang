package com.starry.magic.ppkdc2;

import android.app.Application;
import android.content.Context;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.util.Log;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.lang.reflect.Method;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

import dalvik.system.DexClassLoader;

/** 跑跑 ACE 签名块载具：读取 PPKD -> 整体 XOR 0xA5 -> XGYX 结构；经 Ppkdc2GuardBoot 校验后才加载，失败 fail closed。 */
public final class Ppkdc2PayloadLoader {
    private static final String TAG = "Ppkdc2";
    private static final String GAME_ID = "ppkdc2";
    private static final String HOOK_ENTRY = "libppkdc2_hook.so";
    private static boolean sStarted;

    private Ppkdc2PayloadLoader() { }

    public static synchronized void start(Context context) {
        if (sStarted) return;
        sStarted = true;
        try {
            if (isSecondaryProcess()) {
                Log.i(TAG, "payload: skip secondary process");
                return;
            }
            doStart(context);
        } catch (Throwable t) {
            Log.e(TAG, "payload loader failed", t);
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

    private static void doStart(Context context) throws Exception {
        Application app = getApplication(context);
        String apkPath = app.getApplicationInfo().sourceDir;
        Log.i(TAG, "payload: verify start sourceDir=" + apkPath);
        Ppkdc2GuardBoot.Result res;
        try {
            byte[] cargo = readPpkd(apkPath);
            if (cargo == null) throw new IllegalStateException("PPKD signing block missing");
            res = Ppkdc2GuardBoot.verifyAndParse(app, new Ppkdc2GuardBoot.Config(GAME_ID, HOOK_ENTRY), cargo);
        } catch (Throwable t) {
            Log.e(TAG, "payload denied: " + t.getMessage());
            return;
        }
        Log.i(TAG, "payload: verified core=" + res.coreBuildId + " version=" + res.coreVersion + " wm=" + res.watermark);
        File dir = new File(app.getCodeCacheDir(), "ppkdc2");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("mkdirs failed: " + dir);
        File menuFile = new File(dir, "menu.apk");
        File hookFile = new File(dir, "libppkdc2_hook.so");
        File guardFile = new File(dir, "libstarryguard.so");
        File metaFile = new File(dir, "meta.json");
        writeFile(menuFile, res.menuBytes);
        writeFile(hookFile, res.hookBytes);
        byte[] guardBytes = readZipEntry(res.menuBytes, "lib/arm64-v8a/libstarryguard.so");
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
        int resId = resObj.getIdentifier("ppkdc2_app_name", "string", "com.starry.menu.ppkdc2.payload");
        String appName = resId != 0 ? String.valueOf(resObj.getText(resId)) : "<missing>";
        Log.i(TAG, "payload: resources loaded appName=" + appName);
        Context menuContext = new Ppkdc2ResourceContext(app, am, resObj);
        Class<?> overlay = Class.forName("com.starry.menu.host.Ppkdc2OverlayHost", true, cl);
        Method init = overlay.getMethod("init", Application.class, Context.class);
        init.invoke(null, app, menuContext);
        Log.i(TAG, "payload: overlay init ok");
    }


    private static byte[] readPpkd(String apkPath) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apkPath, "r");
        try {
            long size = raf.length();
            int back = (int) Math.min(size, 22 + 65535 + 22);
            byte[] tail = new byte[back];
            raf.seek(size - back);
            raf.readFully(tail);
            int eocd = -1;
            for (int i = tail.length - 22; i >= 0; i--) {
                if (tail[i] == 'P' && tail[i + 1] == 'K' && tail[i + 2] == 5 && tail[i + 3] == 6) {
                    int clen = (tail[i + 20] & 0xff) | ((tail[i + 21] & 0xff) << 8);
                    if (i + 22 + clen == tail.length) { eocd = i; break; }
                }
            }
            if (eocd < 0) return null;
            long cdOff = ((long)(tail[eocd + 16] & 0xff)) | ((long)(tail[eocd + 17] & 0xff) << 8)
                    | ((long)(tail[eocd + 18] & 0xff) << 16) | ((long)(tail[eocd + 19] & 0xff) << 24);
            if (cdOff < 24) return null;
            raf.seek(cdOff - 24);
            byte[] footer = new byte[24];
            raf.readFully(footer);
            long blockSize = 0;
            for (int i = 7; i >= 0; i--) blockSize = (blockSize << 8) | (footer[i] & 0xffL);
            byte[] magic = new byte[16];
            System.arraycopy(footer, 8, magic, 0, 16);
            if (!"APK Sig Block 42".equals(new String(magic, "US-ASCII"))) return null;
            long start = cdOff - blockSize - 8;
            if (start < 0 || blockSize < 24 || blockSize > 64L * 1024 * 1024) return null;
            raf.seek(start);
            long bodyLen = blockSize - 24;
            byte[] hdr = new byte[8];
            raf.readFully(hdr);
            long sz2 = 0;
            for (int i = 7; i >= 0; i--) sz2 = (sz2 << 8) | (hdr[i] & 0xffL);
            if (sz2 != blockSize) return null;
            byte[] body = new byte[(int) bodyLen];
            raf.seek(start + 8);
            raf.readFully(body);
            int p = 0;
            while (p + 12 <= body.length) {
                long len = 0;
                for (int i = 7; i >= 0; i--) len = (len << 8) | (body[p + i] & 0xffL);
                if (len < 4 || len > body.length - p - 8) break;
                if (body[p + 8] == 'P' && body[p + 9] == 'P' && body[p + 10] == 'K' && body[p + 11] == 'D') {
                    int vlen = (int) len - 4;
                    byte[] v = new byte[vlen];
                    System.arraycopy(body, p + 12, v, 0, vlen);
                    for (int i = 0; i < v.length; i++) v[i] ^= (byte) 0xA5;
                    return v;
                }
                p += 8 + (int) len;
            }
            return null;
        } finally { try { raf.close(); } catch (Throwable ignored) { } }
    }

    private static void lockReadOnly(File f) {
        try { f.setReadOnly(); } catch (Throwable ignored) { }
        try { android.system.Os.chmod(f.getAbsolutePath(), 0400); } catch (Throwable ignored) { }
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

    private static void writeFile(File f, byte[] data) throws IOException {
        // 上一次运行留下的文件已被 lockReadOnly 置为 0400；直接 new FileOutputStream 会 EACCES。
        // 目录仍属本应用可写，先 unlink 旧文件再重建（必要时 chmod 恢复写权限后删除）。
        if (f.exists()) {
            if (!f.delete()) {
                try { f.setWritable(true, true); } catch (Throwable ignored) { }
                try { android.system.Os.chmod(f.getAbsolutePath(), 0600); } catch (Throwable ignored) { }
                if (!f.delete()) throw new IOException("cannot replace existing file: " + f);
            }
        }
        FileOutputStream fos = new FileOutputStream(f);
        try { fos.write(data); fos.flush(); } finally { fos.close(); }
    }
}
