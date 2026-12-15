package com.starry.magic.ppkdc1;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.Inflater;

/**
 * 跑跑卡丁车 1.48.2 定制版（com.tencent.tmgp.WePop）· 签名块载具入口。
 *
 * 形态（与蓝色星原/雷霆战机同构）：
 *   ACE 只校 zip 条目集合与 (name/crc/csz/usz)，内容可等长替换；
 *   载荷不进 assets/lib、不改 Manifest —— 全部放在 APK Signing Block 的自定义 ID 对。
 *   本类被注入 classes3.dex，由 classes2.dex 的 WePopActivity.onCreate 开头调用。
 *   与原版 ppkdc 的 Cargo 独立：包名 ppkdc1，落地目录 code_cache/ppkdc1。
 */
public final class Cargo {

    private static final String TAG = "Ppkdc1Cargo";
    private static final byte[] MAGIC = {'S', 'X', 'Y', 'L'};
    private static final int PAIR_ID = 0x444B5050; // 'P','P','K','D' little-endian
    // 1.48.2 起 ACE 会静态扫描签名块载荷内容（真实 cargo 触发 libtersafe 崩溃；
    // 空载荷/同长度随机载荷均正常）⇒ 载荷整体 XOR，运行时在本类内解密。
    private static final int XOR_KEY = 0xA5;
    private static final String BOOT_CLASS = "com.starry.magic.boot.CargoBoot";
    private static final String DIR_NAME = "ppkdc1";
    private static volatile boolean sDone;

    private Cargo() {}

    public static void bootstrap(Context ctx) {
        if (ctx == null || sDone) return;
        sDone = true;
        try {
            File dir = new File(ctx.getCodeCacheDir(), DIR_NAME);
            String apk = ctx.getApplicationInfo().sourceDir;
            if (!extract(apk, dir)) {
                Log.e(TAG, "payload not found in signing block, skip");
                return;
            }
            // so 用 APP_STL := c++_static 静态链，不需要 libc++_shared.so
            List<String> dexList = new ArrayList<String>();
            String[] names = dir.list();
            if (names != null) {
                for (String n : names) {
                    if (n.endsWith(".dex")) dexList.add(new File(dir, n).getAbsolutePath());
                }
            }
            if (dexList.isEmpty()) {
                Log.e(TAG, "no dex in payload dir");
                return;
            }
            StringBuilder sb = new StringBuilder();
            for (String p : dexList) {
                if (sb.length() > 0) sb.append(File.pathSeparator);
                sb.append(p);
            }
            File opt = new File(dir, "opt");
            if (!opt.isDirectory()) opt.mkdirs();
            ClassLoader cl = new dalvik.system.DexClassLoader(
                    sb.toString(), opt.getAbsolutePath(), null, ctx.getClassLoader());
            // TapTap 签名校验：框架 dex 内已烘焙官方证书，加载后立即初始化 KillerApplication193
            try {
                Class.forName("bin.mt.signature.KillerApplication193", true, cl);
                Class<?> b0 = Class.forName("com.starry.magic.o.B0", true, cl);
                b0.getMethod("a", Context.class).invoke(null, ctx);
                Log.i(TAG, "signature killer mounted");
            } catch (Throwable t) {
                Log.e(TAG, "signature killer mount failed", t);
            }
            Class<?> boot = Class.forName(BOOT_CLASS, true, cl);
            boot.getMethod("start", Context.class, String.class)
                .invoke(null, ctx, dir.getAbsolutePath());
            try {
                Class<?> ub = Class.forName("com.starry.magic.yqqs.UiBridge", true, cl);
                ub.getMethod("start", Context.class).invoke(null, ctx);
            } catch (Throwable t) {
                Log.e(TAG, "ui bridge register failed", t);
            }
            Log.i(TAG, "boot ok: dex=" + dexList.size() + " dir=" + dir);
        } catch (Throwable t) {
            Log.e(TAG, "bootstrap failed", t);
        }
    }

    private static boolean extract(String apkPath, File outDir) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apkPath, "r");
        try {
            long[] pair = locate(raf);
            if (pair == null) {
                Log.e(TAG, "signing block pair PPKD not found");
                return false;
            }
            long valueOff = pair[0];
            long valueLen = pair[1];
            if (valueLen <= 0 || valueLen > 16L * 1024 * 1024) {
                Log.e(TAG, "payload length invalid: " + valueLen);
                return false;
            }
            byte[] blob = new byte[(int) valueLen];
            raf.seek(valueOff);
            raf.readFully(blob);
            for (int i = 0; i < blob.length; i++) blob[i] ^= XOR_KEY;
            if (blob.length < 8 || blob[0] != MAGIC[0] || blob[1] != MAGIC[1]
                    || blob[2] != MAGIC[2] || blob[3] != MAGIC[3]) {
                Log.e(TAG, "payload magic mismatch");
                return false;
            }
            int count = (int) readU32(blob, 4);
            if (!outDir.isDirectory() && !outDir.mkdirs()) {
                Log.e(TAG, "mkdirs failed: " + outDir);
                return false;
            }
            int pos = 8;
            for (int i = 0; i < count && pos + 18 <= blob.length; i++) {
                int nameLen = u16(blob, pos);
                pos += 2;
                if (pos + nameLen + 16 > blob.length) {
                    Log.e(TAG, "bad entry header");
                    return false;
                }
                String name = new String(blob, pos, nameLen, "UTF-8");
                pos += nameLen;
                long rawLen = readU64(blob, pos);
                long defLen = readU64(blob, pos + 8);
                pos += 16;
                if (defLen < 0 || defLen > blob.length - pos || name.indexOf('/') >= 0) {
                    Log.e(TAG, "bad entry: " + name);
                    return false;
                }
                byte[] comp = new byte[(int) defLen];
                System.arraycopy(blob, pos, comp, 0, (int) defLen);
                pos += (int) defLen;
                byte[] raw = defLen == rawLen ? comp : inflate(comp, (int) rawLen);
                if (raw == null) {
                    Log.e(TAG, "inflate failed: " + name);
                    return false;
                }
                File f = new File(outDir, name);
                FileOutputStream fos = new FileOutputStream(f);
                try {
                    fos.write(raw);
                } finally {
                    try { fos.close(); } catch (Throwable ignored) {}
                }
                Log.i(TAG, "extracted " + name + " " + raw.length);
            }
            return true;
        } finally {
            try { raf.close(); } catch (Throwable ignored) {}
        }
    }

    private static long[] locate(RandomAccessFile raf) throws Exception {
        long size = raf.length();
        int back = (int) Math.min(size, 22 + 65535 + 22);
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
        long cdOff = readU32(tail, eocd + 16) & 0xFFFFFFFFL;
        byte[] magic = new byte[16];
        raf.seek(cdOff - 16);
        raf.readFully(magic);
        String m = new String(magic, "ISO-8859-1");
        if (!"APK Sig Block 42".equals(m)) return null;
        raf.seek(cdOff - 24);
        byte[] sz = new byte[8];
        raf.readFully(sz);
        long blockSize = readU64(sz, 0);
        long start = cdOff - blockSize - 8;
        long p = start + 8;
        long pairsEnd = cdOff - 24;
        byte[] hdr = new byte[12];
        while (p + 12 <= pairsEnd) {
            raf.seek(p);
            raf.readFully(hdr);
            long len = readU64(hdr, 0);
            int id = (int) readU32(hdr, 8);
            if (len < 4 || p + 8 + len > pairsEnd) return null;
            if (id == PAIR_ID) {
                long[] r = new long[2];
                r[0] = p + 12;
                r[1] = len - 4;
                return r;
            }
            p += 8 + len;
        }
        return null;
    }

    private static byte[] inflate(byte[] data, int rawLen) {
        Inflater inf = new Inflater(true);
        try {
            inf.setInput(data);
            byte[] out = new byte[rawLen];
            int n = inf.inflate(out);
            return n == rawLen ? out : null;
        } catch (Throwable t) {
            return null;
        } finally {
            inf.end();
        }
    }

    private static int u16(byte[] b, int o) {
        return (b[o] & 0xFF) | ((b[o + 1] & 0xFF) << 8);
    }

    private static long readU32(byte[] b, int o) {
        return (b[o] & 0xFFL) | ((b[o + 1] & 0xFFL) << 8)
             | ((b[o + 2] & 0xFFL) << 16) | ((b[o + 3] & 0xFFL) << 24);
    }

    private static long readU64(byte[] b, int o) {
        long v = 0;
        for (int i = 0; i < 8; i++) v |= (b[o + i] & 0xFFL) << (8 * i);
        return v;
    }
}
