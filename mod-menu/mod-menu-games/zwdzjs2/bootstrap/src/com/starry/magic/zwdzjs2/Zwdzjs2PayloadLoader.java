package com.starry.magic.zwdzjs2;

import android.app.Application;
import android.content.Context;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.util.Log;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.lang.reflect.Method;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

import dalvik.system.DexClassLoader;

/** 从自身 APK 的 XGYX 签名块读取载荷，释放并加载菜单。任何失败只记日志，不阻断游戏。 */
public final class Zwdzjs2PayloadLoader {
    private static final String TAG = "Zwdzjs2";
    private static final String BLOCK_ID = "XGYX";
    private static final String GAME_ID = "zwdzjs2";
    private static boolean sStarted;

    private Zwdzjs2PayloadLoader() { }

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
        Log.i(TAG, "payload: sourceDir=" + apkPath);
        byte[] block = readSigningBlock(new File(apkPath), BLOCK_ID);
        if (block == null) throw new IllegalStateException("XGYX signing block missing");
        Log.i(TAG, "payload: block bytes=" + block.length);
        List<Entry> entries = parseContainer(block);
        byte[] menuBytes = null;
        byte[] hookBytes = null;
        byte[] metaBytes = null;
        for (Entry e : entries) {
            if ("menu.apk".equals(e.name)) menuBytes = e.data;
            else if ("libzwdzjs2_hook.so".equals(e.name)) hookBytes = e.data;
            else if ("meta.json".equals(e.name)) metaBytes = e.data;
        }
        if (menuBytes == null || hookBytes == null) throw new IllegalStateException("payload entries missing");
        File dir = new File(app.getCodeCacheDir(), "zwdzjs2");
        if (!dir.exists() && !dir.mkdirs()) throw new IOException("mkdirs failed: " + dir);
        File menuFile = new File(dir, "menu.apk");
        File hookFile = new File(dir, "libzwdzjs2_hook.so");
        File metaFile = new File(dir, "meta.json");
        writeFile(menuFile, menuBytes);
        writeFile(hookFile, hookBytes);
        if (metaBytes != null) writeFile(metaFile, metaBytes);
        Log.i(TAG, "payload: extracted menu=" + menuBytes.length + " hook=" + hookBytes.length);
        File guardFile = new File(dir, "libstarryguard.so");
        extractZipEntry(menuFile, "lib/arm64-v8a/libstarryguard.so", guardFile);
        Log.i(TAG, "payload: guard so=" + guardFile.length());
        System.load(hookFile.getAbsolutePath());
        Log.i(TAG, "payload: hook loaded");
        System.setProperty("starry.guard.lib", guardFile.getAbsolutePath());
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
        Resources res = new Resources(am, app.getResources().getDisplayMetrics(), app.getResources().getConfiguration());
        int resId = res.getIdentifier("zwdzjs2_app_name", "string", "com.starry.menu.zwdzjs2.payload");
        String appName = resId != 0 ? String.valueOf(res.getText(resId)) : "<missing>";
        Log.i(TAG, "payload: resources loaded appName=" + appName);
        Context menuContext = new Zwdzjs2ResourceContext(app, am, res);
        Class<?> overlay = Class.forName("com.starry.menu.host.Zwdzjs2OverlayHost", true, cl);
        Method init = overlay.getMethod("init", Application.class, Context.class);
        init.invoke(null, app, menuContext);
        Log.i(TAG, "payload: overlay init ok");
    }

    private static final class Entry {
        String name;
        byte[] data;
    }

    private static List<Entry> parseContainer(byte[] b) throws Exception {
        int p = 0;
        if (b.length < 10 || b[0] != 'X' || b[1] != 'G' || b[2] != 'Y' || b[3] != 'X') {
            throw new IllegalStateException("bad XGYX magic");
        }
        p = 4;
        int version = u16(b, p); p += 2;
        int flags = u16(b, p); p += 2;
        int gameLen = b[p++] & 0xff;
        if (p + gameLen > b.length) throw new IllegalStateException("bad game id");
        String gameId = new String(b, p, gameLen, "UTF-8"); p += gameLen;
        if (!GAME_ID.equals(gameId)) throw new IllegalStateException("game id mismatch: " + gameId);
        if (p + 2 > b.length) throw new IllegalStateException("bad count");
        int count = u16(b, p); p += 2;
        List<Entry> out = new ArrayList<Entry>();
        for (int i = 0; i < count; i++) {
            if (p + 1 + 2 > b.length) throw new IllegalStateException("truncated entry");
            p++; // type
            int nameLen = u16(b, p); p += 2;
            if (p + nameLen + 4 + 32 > b.length) throw new IllegalStateException("truncated entry header");
            String name = new String(b, p, nameLen, "UTF-8"); p += nameLen;
            long dataLen = u32(b, p); p += 4;
            byte[] want = new byte[32];
            System.arraycopy(b, p, want, 0, 32); p += 32;
            if (dataLen < 0 || dataLen > 64L * 1024 * 1024 || p + dataLen > b.length) {
                throw new IllegalStateException("bad data len for " + name);
            }
            byte[] data = new byte[(int) dataLen];
            System.arraycopy(b, p, data, 0, (int) dataLen); p += (int) dataLen;
            byte[] got = MessageDigest.getInstance("SHA-256").digest(data);
            if (!MessageDigest.isEqual(want, got)) throw new IllegalStateException("sha256 mismatch: " + name);
            Entry e = new Entry(); e.name = name; e.data = data; out.add(e);
        }
        Log.i(TAG, "payload: container v" + version + " flags=" + flags + " entries=" + out.size());
        return out;
    }

    private static byte[] readSigningBlock(File apk, String wantId) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apk, "r");
        try {
            long size = raf.length();
            int back = (int) Math.min(size, 22 + 65535 + 22);
            raf.seek(size - back);
            byte[] tail = new byte[back];
            raf.readFully(tail);
            int eocd = -1;
            for (int i = tail.length - 22; i >= 0; i--) {
                if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
                    int clen = u16(tail, i + 20);
                    if (i + 22 + clen == tail.length) { eocd = i; break; }
                }
            }
            if (eocd < 0) throw new IllegalStateException("EOCD not found");
            long eocdAbs = size - back + eocd;
            raf.seek(eocdAbs + 16);
            byte[] four = new byte[4];
            raf.readFully(four);
            long cdOff = u32(four, 0) & 0xffffffffL;
            if (cdOff < 24) return null;
            raf.seek(cdOff - 24);
            byte[] footer = new byte[24];
            raf.readFully(footer);
            long blockSize = u64(footer, 0);
            byte[] magic = new byte[16];
            System.arraycopy(footer, 8, magic, 0, 16);
            if (!"APK Sig Block 42".equals(new String(magic, "US-ASCII"))) return null;
            long start = cdOff - blockSize - 8;
            if (start < 0 || blockSize < 24 || blockSize > 64L * 1024 * 1024) return null;
            raf.seek(start);
            byte[] hdr = new byte[8];
            raf.readFully(hdr);
            if (u64(hdr, 0) != blockSize) return null;
            int bodyLen = (int) (blockSize - 24);
            byte[] body = new byte[bodyLen];
            raf.seek(start + 8);
            raf.readFully(body);
            int p = 0;
            byte[] want = wantId.getBytes("US-ASCII");
            while (p + 12 <= body.length) {
                long len = u64(body, p);
                if (len < 4 || len > body.length - p - 8) break;
                boolean match = true;
                for (int i = 0; i < 4; i++) if (body[p + 8 + i] != want[i]) { match = false; break; }
                if (match) {
                    byte[] val = new byte[(int) len - 4];
                    System.arraycopy(body, p + 12, val, 0, val.length);
                    return val;
                }
                p += 8 + (int) len;
            }
            return null;
        } finally {
            raf.close();
        }
    }

    private static void extractZipEntry(File zip, String name, File out) throws Exception {
        ZipFile zf = new ZipFile(zip);
        try {
            ZipEntry e = zf.getEntry(name);
            if (e == null) throw new IllegalStateException("missing zip entry " + name);
            InputStream in = zf.getInputStream(e);
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) bos.write(buf, 0, n);
            in.close();
            writeFile(out, bos.toByteArray());
        } finally {
            zf.close();
        }
    }

    private static void writeFile(File f, byte[] data) throws IOException {
        FileOutputStream fos = new FileOutputStream(f);
        try { fos.write(data); fos.flush(); } finally { fos.close(); }
    }

    private static int u16(byte[] b, int p) { return (b[p] & 0xff) | ((b[p + 1] & 0xff) << 8); }
    private static long u32(byte[] b, int p) {
        return (b[p] & 0xffL) | ((b[p + 1] & 0xffL) << 8) | ((b[p + 2] & 0xffL) << 16) | ((b[p + 3] & 0xffL) << 24);
    }
    private static long u64(byte[] b, int p) {
        long v = 0;
        for (int i = 7; i >= 0; i--) v = (v << 8) | (b[p + i] & 0xffL);
        return v;
    }
}
