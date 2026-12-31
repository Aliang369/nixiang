package com.starry.magic.wlda;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

/**
 * 蔚蓝档案 3.0.2 · 签名块载具入口（ACE 兼容薄引导）。
 * 注入官方 classes2.dex 的只有本类（由 TechApplication.onCreate 在 super.onCreate 前调用）；
 * 其余框架代码（WldaBoot/WldaPayloadLoader/GuardBoot/WldaHooks 等）打包成独立 framework.dex，
 * 放进 APK Signing Block XGYX（整包 XOR 0xA5），官方 ZIP 不新增任何条目。
 */
public final class WldaCargo {
    private static final String TAG = "WldaCargo";
    private static final byte[] MAGIC = {'X', 'G', 'Y', 'X'};
    private static final byte[] BLOCK_MAGIC = "APK Sig Block 42".getBytes(StandardCharsets.US_ASCII);
    private static final int XOR_KEY = 0xA5;
    private static volatile boolean sDone;

    private WldaCargo() {}

    public static void bootstrap(Context ctx) {
        if (ctx == null || sDone) return;
        sDone = true;
        try {
            if (!isMainProcess()) {
                Log.i(TAG, "skip secondary process");
                return;
            }
            File dir = new File(ctx.getCodeCacheDir(), "wlda_fw");
            File fw = new File(dir, "framework.dex");
            if (!writeFrameworkFromCargo(ctx.getApplicationInfo().sourceDir, fw)) {
                Log.e(TAG, "framework.dex extract failed");
                return;
            }
            File opt = new File(dir, "opt");
            if (!opt.isDirectory()) opt.mkdirs();
            dalvik.system.DexClassLoader cl = new dalvik.system.DexClassLoader(
                    fw.getAbsolutePath(), opt.getAbsolutePath(), null, ctx.getClassLoader());
            try {
                Class<?> boot = Class.forName("com.starry.magic.wlda.WldaBoot", true, cl);
                boot.getMethod("bootstrap", Context.class).invoke(null, ctx);
                Log.i(TAG, "framework loaded ok");
            } catch (Throwable t) {
                Log.e(TAG, "framework bootstrap failed", t);
            }
        } catch (Throwable t) {
            Log.e(TAG, "bootstrap failed", t);
        }
    }

    private static boolean isMainProcess() {
        FileInputStream fis = null;
        try {
            fis = new FileInputStream("/proc/self/cmdline");
            byte[] buf = new byte[256];
            int n = fis.read(buf);
            if (n <= 0) return true;
            String cmd = new String(buf, 0, n, "UTF-8");
            int z = cmd.indexOf('\0');
            if (z >= 0) cmd = cmd.substring(0, z);
            return cmd.indexOf(':') < 0;
        } catch (Throwable t) {
            return true;
        } finally {
            try { if (fis != null) fis.close(); } catch (Throwable ignored) { }
        }
    }

    /** 按 APK Signing Block pair 结构精确读取 ID 为 "XGYX" 的项，不靠固定窗口扫字符串。 */
    private static byte[] readPairById(String apkPath, byte[] wantId) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apkPath, "r");
        try {
            long size = raf.length();
            int back = (int) Math.min(size, 22L + 65535L + 22L);
            byte[] tail = new byte[back];
            raf.seek(size - back);
            raf.readFully(tail);
            int eocd = -1;
            for (int i = tail.length - 22; i >= 0; i--) {
                if (tail[i] == 'P' && tail[i + 1] == 'K' && tail[i + 2] == 5 && tail[i + 3] == 6) {
                    int clen = u16(tail, i + 20);
                    if (i + 22 + clen == tail.length) { eocd = i; break; }
                }
            }
            if (eocd < 0) return null;
            long cdOff = u32(tail, eocd + 16) & 0xffffffffL;
            if (cdOff < 24) return null;
            byte[] footer = new byte[24];
            raf.seek(cdOff - 24);
            raf.readFully(footer);
            long blockSize = u64(footer, 0);
            byte[] magic = new byte[16];
            System.arraycopy(footer, 8, magic, 0, 16);
            if (!java.util.Arrays.equals(BLOCK_MAGIC, magic)) return null;
            if (blockSize < 24 || blockSize > 64L * 1024 * 1024) return null;
            long start = cdOff - blockSize - 8;
            if (start < 0) return null;
            byte[] hdr = new byte[8];
            raf.seek(start);
            raf.readFully(hdr);
            if (u64(hdr, 0) != blockSize) return null;
            int bodyLen = (int) (blockSize - 24);
            byte[] body = new byte[bodyLen];
            raf.seek(start + 8);
            raf.readFully(body);
            int p = 0;
            while (p + 12 <= body.length) {
                long len = u64(body, p);
                if (len < 4 || len > body.length - p - 8) break;
                boolean match = true;
                for (int i = 0; i < 4; i++) if (body[p + 8 + i] != wantId[i]) { match = false; break; }
                if (match) {
                    byte[] val = new byte[(int) len - 4];
                    System.arraycopy(body, p + 12, val, 0, val.length);
                    return val;
                }
                p += 8 + (int) len;
            }
            return null;
        } finally {
            try { raf.close(); } catch (Throwable ignored) { }
        }
    }

    private static boolean writeFrameworkFromCargo(String apkPath, File outFile) throws Exception {
        byte[] blob = readPairById(apkPath, MAGIC);
        if (blob == null) { Log.e(TAG, "XGYX pair not found"); return false; }
        if (blob.length < 4 || blob[0] != MAGIC[0] || blob[1] != MAGIC[1]
                || blob[2] != MAGIC[2] || blob[3] != MAGIC[3]) {
            for (int i = 0; i < blob.length; i++) blob[i] ^= XOR_KEY;
        }
        if (blob.length < 10 || blob[0] != MAGIC[0] || blob[1] != MAGIC[1]
                || blob[2] != MAGIC[2] || blob[3] != MAGIC[3]) {
            Log.e(TAG, "cargo magic mismatch");
            return false;
        }
        int p2 = 8;
        int gidLen = blob[p2] & 0xFF; p2 += 1 + gidLen;
        if (p2 + 2 > blob.length) return false;
        int count = u16(blob, p2); p2 += 2;
        byte[] fwBytes = null;
        for (int i = 0; i < count; i++) {
            if (p2 + 3 > blob.length) return false;
            p2 += 1; // entry type
            int nlen = u16(blob, p2); p2 += 2;
            if (p2 + nlen + 4 + 32 > blob.length) return false;
            String name = new String(blob, p2, nlen, "UTF-8"); p2 += nlen;
            long dlen = u32(blob, p2); p2 += 4 + 32; // skip 32B sha256（后续 GuardBoot 再做密码学校验）
            if (dlen < 0 || p2 + dlen > blob.length) return false;
            if ("framework.dex".equals(name)) {
                fwBytes = new byte[(int) dlen];
                System.arraycopy(blob, p2, fwBytes, 0, (int) dlen);
            }
            p2 += (int) dlen;
        }
        if (fwBytes == null || fwBytes.length == 0) { Log.e(TAG, "framework.dex entry missing"); return false; }
        File parent = outFile.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) return false;
        File tmp = new File(parent, "framework.dex.tmp");
        if (tmp.exists()) { try { tmp.setWritable(true); tmp.delete(); } catch (Throwable ignored) { } }
        FileOutputStream fos = new FileOutputStream(tmp, false);
        try { fos.write(fwBytes); fos.flush(); } finally { fos.close(); }
        if (outFile.exists()) {
            try { outFile.setWritable(true); } catch (Throwable ignored) { }
            if (!outFile.delete()) { tmp.delete(); return false; }
        }
        if (!tmp.renameTo(outFile)) {
            FileOutputStream dst = new FileOutputStream(outFile, false);
            try { dst.write(fwBytes); dst.flush(); } finally { dst.close(); }
            tmp.delete();
        }
        try { android.system.Os.chmod(outFile.getAbsolutePath(), 0400); } catch (Throwable ignored) { }
        Log.i(TAG, "extracted framework.dex " + fwBytes.length + " bytes");
        return true;
    }

    private static long u64(byte[] b, int off) {
        long v = 0;
        for (int i = 7; i >= 0; i--) v = (v << 8) | (b[off + i] & 0xFFL);
        return v;
    }

    private static long u32(byte[] b, int off) {
        return (b[off] & 0xFFL) | ((b[off+1] & 0xFFL) << 8) | ((b[off+2] & 0xFFL) << 16) | ((b[off+3] & 0xFFL) << 24);
    }

    private static int u16(byte[] b, int off) {
        return (b[off] & 0xFF) | ((b[off+1] & 0xFF) << 8);
    }
}
