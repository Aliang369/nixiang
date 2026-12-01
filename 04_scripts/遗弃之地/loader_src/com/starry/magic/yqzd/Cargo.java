package com.starry.magic.yqzd;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.Inflater;

/**
 * 遗弃之地 0.1.70（com.hortor.yqzd）载具入口（形态同蓝色星原，自有实现）。
 *
 * <p>形态约束（实测，见 10_docs/蓝色星原/斌哥改包抓点.md §14.1）：
 * ACE 只校非 META-INF 条目的 (name/crc/csz/usz) 与条目集合，内容可等长替换；
 * 因此载荷不进 assets、不进 lib、不改 Manifest —— 全部放进 APK Signing Block 的自定义
 * ID 对（本包用 "YQZD"），运行时解到 code_cache 再加载。
 *
 * <p>容器格式（自有，非任何第三方格式）：
 * <pre>
 *   magic  "YQZD"            4B
 *   count  u32               4B
 *   条目N:  nameLen u16 | name bytes | rawLen u64 | deflateLen u64 | deflate bytes(raw)
 * </pre>
 *
 * <p>本类只做三件事：从签名块取载荷 → 落到 code_cache/starry/ → DexClassLoader 加载框架 dex
 * 并反射 {@code com.starry.magic.boot.CargoBoot#start(Context, String)}。
 * 任何失败只记日志，绝不让游戏崩。
 */
public final class Cargo {

    private static final String TAG = "StarryYqzd";
    private static final byte[] MAGIC = {'Y', 'Q', 'Z', 'D'};
    private static final int PAIR_ID = 0x445A5159; // 字节 'Y','Q','Z','D' 按小端读成 uint32
    private static final String BOOT_CLASS = "com.starry.magic.boot.CargoBoot";
    private static final String DIR_NAME = "starry";
    private static volatile boolean sDone;
    /** 框架 DexClassLoader：供 native 反向解析框架类（com.starry.magic.cocos.CocosJsBridge 等）。 */
    private static ClassLoader sLoader;
    private static android.app.Activity sAct;

    private Cargo() {}

    /** 由 UnityPlayerActivity.onCreate 里注入的一行 smali 调用。 */
    public static void bootstrap(Context ctx) {
        if (ctx == null || sDone) return;
        if (ctx instanceof android.app.Activity) sAct = (android.app.Activity) ctx;
        sDone = true;
        try {
            File dir = new File(ctx.getCodeCacheDir(), DIR_NAME);
            String apk = ctx.getApplicationInfo().sourceDir;
            if (!extract(apk, dir)) {
                Log.e(TAG, "payload not found in signing block, skip");
                return;
            }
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
            sLoader = cl;
            Class<?> boot = Class.forName(BOOT_CLASS, true, cl);
            boot.getMethod("start", Context.class, String.class)
                .invoke(null, ctx, dir.getAbsolutePath());
            Log.i(TAG, "boot ok: dex=" + dexList.size() + " dir=" + dir);
        } catch (Throwable t) {
            Log.e(TAG, "bootstrap failed", t);
        }
    }

    /** native 侧反射入口：取框架类加载器（未初始化时返回 null）。 */
    public static ClassLoader getLoader() {
        return sLoader;
    }

    /** 在游戏线程执行 JS（Cocos 3.x：CocosHelper.runOnGameThread + CocosJavascriptJavaBridge.evalString）。 */
    public static void evalJs(final String js) {
        if (js == null || js.length() == 0) return;
        try {
            final java.lang.reflect.Method eval =
                    Class.forName("com.cocos.lib.CocosJavascriptJavaBridge").getMethod("evalString", String.class);
            Runnable task = new Runnable() {
                public void run() {
                    try {
                        eval.invoke(null, js);
                    } catch (Throwable t) {
                        Log.w(TAG, "evalString failed", t);
                    }
                }
            };
            Class<?> helper = Class.forName("com.cocos.lib.CocosHelper");
            helper.getMethod("runOnGameThread", Runnable.class).invoke(null, task);
        } catch (Throwable t) {
            Log.w(TAG, "evalJs failed", t);
        }
    }

    private static boolean extract(String apkPath, File outDir) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apkPath, "r");
        try {
            long[] pair = locate(raf);
            if (pair == null) {
                Log.e(TAG, "signing block pair YQZD not found");
                return false;
            }
            long valueOff = pair[0];
            long valueLen = pair[1];
            byte[] head = new byte[(int) Math.min(valueLen, 8)];
            raf.seek(valueOff);
            raf.readFully(head);
            if (head.length < 8 || head[0] != MAGIC[0] || head[1] != MAGIC[1]
                    || head[2] != MAGIC[2] || head[3] != MAGIC[3]) {
                Log.e(TAG, "payload magic mismatch");
                return false;
            }
            int count = (int) readU32(head, 4);
            if (!outDir.isDirectory() && !outDir.mkdirs()) {
                Log.e(TAG, "mkdirs failed: " + outDir);
                return false;
            }
            long pos = valueOff + 8;
            long end = valueOff + valueLen;
            for (int i = 0; i < count && pos + 18 <= end; i++) {
                raf.seek(pos);
                byte[] nb = new byte[2];
                raf.readFully(nb);
                int nameLen = u16(nb, 0);
                byte[] nameBuf = new byte[nameLen];
                raf.readFully(nameBuf);
                String name = new String(nameBuf, "UTF-8");
                byte[] lb = new byte[16];
                raf.readFully(lb);
                long rawLen = readU64(lb, 0);
                long defLen = readU64(lb, 8);
                pos = pos + 2 + nameLen + 16;
                if (defLen < 0 || pos + defLen > end || name.indexOf('/') >= 0) {
                    Log.e(TAG, "bad entry: " + name);
                    return false;
                }
                byte[] comp = new byte[(int) defLen];
                raf.readFully(comp);
                pos += defLen;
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

    /** 返回 [valueOffset, valueLength]；找不到返回 null。 */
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

    /** zip/签名块字段一律小端（与 readU32 一致，勿改）。 */
    private static long readU64(byte[] b, int o) {
        long v = 0;
        for (int i = 0; i < 8; i++) v |= (b[o + i] & 0xFFL) << (8 * i);
        return v;
    }
}
