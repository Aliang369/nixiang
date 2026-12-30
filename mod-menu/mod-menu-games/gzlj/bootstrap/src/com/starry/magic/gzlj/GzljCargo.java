package com.starry.magic.gzlj;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.List;

/**
 * 公主连结 12.6.1 · 签名块载具入口（ACE 兼容薄引导）。
 * 注入官方 classes.dex 的只有本类（一个加载器），由 App.onCreate 首行调用；
 * 全部框架代码打包成独立 framework dex，放进 APK Signing Block XGYX（整包 XOR 0xA5）。
 */
public final class GzljCargo {
    private static final String TAG = "GzljCargo";
    private static final String DIR_NAME = "gzlj_fw";
    private static final byte[] MAGIC = {'X', 'G', 'Y', 'X'};
    private static final int XOR_KEY = 0xA5;
    private static volatile boolean sDone;

    private GzljCargo() {}

    public static void bootstrap(Context ctx) {
        if (ctx == null || sDone) return;
        sDone = true;
        try {
            File dir = new File(ctx.getCodeCacheDir(), DIR_NAME);
            String apk = ctx.getApplicationInfo().sourceDir;
            if (!extract(apk, dir)) {
                Log.e(TAG, "payload not found in signing block");
                return;
            }
            List<String> dexList = new ArrayList<String>();
            String[] names = dir.list();
            if (names != null) {
                for (String n : names) {
                    if (n.endsWith(".dex")) dexList.add(new File(dir, n).getAbsolutePath());
                }
            }
            if (dexList.isEmpty()) { Log.e(TAG, "no dex in payload dir"); return; }
            StringBuilder sb = new StringBuilder();
            for (String p : dexList) {
                if (sb.length() > 0) sb.append(File.pathSeparator);
                sb.append(p);
            }
            File opt = new File(dir, "opt");
            if (!opt.isDirectory()) opt.mkdirs();
            ClassLoader cl = new dalvik.system.DexClassLoader(
                    sb.toString(), opt.getAbsolutePath(), null, ctx.getClassLoader());
            try {
                Class<?> boot = Class.forName("com.starry.magic.gzlj.GzljBoot", true, cl);
                boot.getMethod("bootstrap", Context.class).invoke(null, ctx);
            } catch (Throwable t) {
                Log.e(TAG, "framework bootstrap failed", t);
            }
            Log.i(TAG, "framework loaded dex=" + dexList.size());
        } catch (Throwable t) {
            Log.e(TAG, "bootstrap failed", t);
        }
    }

    /** 从自身 APK 的签名块读出 XGYX cargo（整包 XOR 0xA5），解到 code_cache。 */
    private static boolean extract(String apkPath, File outDir) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apkPath, "r");
        try {
            long size = raf.length();
            int scanLen = (int) Math.min(size, 22 + 65535 + 32);
            byte[] tail = new byte[scanLen];
            raf.seek(size - scanLen);
            raf.readFully(tail, 0, scanLen);
            int eocd = -1;
            for (int i = scanLen - 22; i >= 0; i--) {
                if (tail[i] == 'P' && tail[i + 1] == 'K' && tail[i + 2] == 5 && tail[i + 3] == 6) { eocd = i; break; }
            }
            if (eocd < 0) { Log.e(TAG, "EOCD not found"); return false; }
            long cdOff = readU32(tail, eocd + 16);
            long regionStart = Math.max(0, cdOff - 2L * 1024 * 1024);
            int rlen = (int) (cdOff - regionStart);
            byte[] region = new byte[rlen];
            raf.seek(regionStart);
            raf.readFully(region);
            long valueOff = -1, valueLen = 0;
            for (int i = rlen - 4; i >= 0; i--) {
                boolean xgyx = (region[i] == 'X' && region[i+1] == 'G' && region[i+2] == 'Y' && region[i+3] == 'X');
                if (!xgyx) continue;
                if (i < 8) break;
                long ln = readU64(region, i - 8);
                if (ln > 4 && ln < 32L * 1024 * 1024 && (long) i + 4 + (ln - 4) <= rlen) {
                    valueOff = regionStart + i + 4;
                    valueLen = ln - 4;
                    break;
                }
            }
            if (valueOff < 0) { Log.e(TAG, "cargo pair not found"); return false; }
            byte[] blob = new byte[(int) valueLen];
            raf.seek(valueOff);
            raf.readFully(blob);
            for (int i = 0; i < blob.length; i++) blob[i] ^= XOR_KEY;
            if (blob.length < 8 || blob[0] != MAGIC[0] || blob[1] != MAGIC[1]
                    || blob[2] != MAGIC[2] || blob[3] != MAGIC[3]) {
                Log.e(TAG, "cargo magic mismatch");
                return false;
            }
            int p2 = 8;
            int gidLen = blob[p2] & 0xFF; p2 += 1 + gidLen;
            if (p2 + 2 > blob.length) { Log.e(TAG, "bad container header"); return false; }
            int count = (int) readU16(blob, p2); p2 += 2;
            if (!outDir.isDirectory() && !outDir.mkdirs()) { Log.e(TAG, "mkdirs failed"); return false; }
            for (int i = 0; i < count && p2 + 18 <= blob.length; i++) {
                p2 += 1;
                int nlen = (int) readU16(blob, p2); p2 += 2;
                String name = new String(blob, p2, nlen, "UTF-8"); p2 += nlen;
                long dlen = readU32(blob, p2); p2 += 4 + 32;
                if (p2 + dlen > blob.length) { Log.e(TAG, "truncated entry " + name); return false; }
                File f = new File(outDir, name);
                if (f.exists()) {
                    try { f.setWritable(true); } catch (Throwable ignored) {}
                    try { android.system.Os.chmod(f.getAbsolutePath(), 0600); } catch (Throwable ignored) {}
                    if (!f.delete()) {
                        File tmp = new File(f.getParentFile(), f.getName() + ".new");
                        try { if (tmp.exists()) tmp.delete(); } catch (Throwable ignored) {}
                        if (tmp.exists()) { Log.e(TAG, "stale payload not removable: " + f); return false; }
                        f = tmp;
                    }
                }
                File parent = f.getParentFile();
                if (parent != null && !parent.isDirectory()) parent.mkdirs();
                FileOutputStream fos = new FileOutputStream(f, false);
                try { fos.write(blob, p2, (int) dlen); } finally { fos.close(); }
                try { f.setReadOnly(); android.system.Os.chmod(f.getAbsolutePath(), 0400); } catch (Throwable ignored) {}
                p2 += (int) dlen;
            }
            Log.i(TAG, "extracted " + count + " entries");
            return true;
        } finally {
            try { raf.close(); } catch (Throwable ignored) {}
        }
    }

    private static long readU64(byte[] b, int off) {
        long v = 0;
        for (int i = 7; i >= 0; i--) v = (v << 8) | (b[off + i] & 0xFFL);
        return v;
    }

    private static long readU32(byte[] b, int off) {
        return (b[off] & 0xFFL) | ((b[off+1] & 0xFFL) << 8) | ((b[off+2] & 0xFFL) << 16) | ((b[off+3] & 0xFFL) << 24);
    }

    private static int readU16(byte[] b, int off) {
        return (b[off] & 0xFF) | ((b[off+1] & 0xFF) << 8);
    }
}
