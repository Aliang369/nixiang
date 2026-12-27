package com.starry.magic.yqqs;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.List;

/**
 * 元气骑士 8.9.0 · 签名块载具入口（ACE 兼容薄引导）。
 *
 * 形态（与 8.8.1 一致，2026-12-27 复刻）：
 *   注入官方 classes.dex 的**只有本类**（一个加载器），由 BasePlayerApplication.onCreate 首行调用；
 *   全部框架代码（YqqsBoot / YqqsPayloadLoader / YqqsHooks / UiBridge / GuardBoot / killer）
 *   打包成独立 framework dex，放进 APK Signing Block 的 PPKD 自定义 ID 对。
 *
 * 目的：官方 classes.dex 只多出一个类，避免游戏侧按 dex 内容判「非法包体」。
 */
public final class YqqsCargo {

    private static final String TAG = "YqqsCargo";
    private static final String DIR_NAME = "yqqs_fw";
    /** cargo 容器魔数（与 xgyx_tool.py 的 XGYX 容器一致，整包 XOR 后写入）。 */
    private static final byte[] MAGIC = {'X', 'G', 'Y', 'X'};
    private static final int XOR_KEY = 0xA5;
    private static volatile boolean sDone;
    private static volatile boolean sEarlyDone;
    private static ClassLoader sEarlyLoader;

    private YqqsCargo() {}

    /**
     * 早期挂载入口：由官方 attachBaseContext 首行（invoke-super 之前）调用。
     *
     * 为什么必须在这里：attachBaseContext 早于 onCreate，ACE 的 AceApplication 正是在
     * attachBaseContext 里加载 libtprt 并做校验；游戏/TapTap 若在该阶段或更早取签名，
     * 只在 onCreate 挂 killer 就已经晚了（实测 probe 显示挂载后 PackageManager 已是官方值，
     * 但游戏仍上报真实证书 SHA-1）。
     * 这里只做「装签名 killer」这一件轻量的事，DEX 解压与框架装载仍留给 bootstrap，
     * 避免在 attachBaseContext 阶段做重 IO 拖慢启动。
     */
    public static void mountEarly(Context ctx) {
        if (ctx == null || sEarlyDone) return;
        sEarlyDone = true;
        try {
            android.content.pm.ApplicationInfo ai = ctx.getApplicationInfo();
            String apk = ai.sourceDir;
            // attachBaseContext 阶段 getCodeCacheDir()/getCacheDir() 可能尚未可用，
            // 用 ApplicationInfo.dataDir（invoke-super 之前就确定）拼出同一目录。
            File dir = ai.dataDir == null ? new File(ctx.getCodeCacheDir(), DIR_NAME)
                    : new File(ai.dataDir + "/code_cache/" + DIR_NAME);
            // 复用上次已解出的 framework dex；没有就先解一次（解压是幂等的）
            File[] dexes = dir.listFiles();
            boolean hasDex = false;
            if (dexes != null) {
                for (File f : dexes) if (f.getName().endsWith(".dex")) { hasDex = true; break; }
            }
            if (!hasDex && !extract(apk, dir)) {
                Log.e(TAG, "early: payload not found in signing block");
                return;
            }
            List<String> dexList = new ArrayList<String>();
            File[] files = dir.listFiles();
            if (files != null) {
                for (File f : files) if (f.getName().endsWith(".dex")) dexList.add(f.getAbsolutePath());
            }
            if (dexList.isEmpty()) { Log.e(TAG, "early: no dex in payload dir"); return; }
            StringBuilder sb = new StringBuilder();
            for (String s : dexList) {
                if (sb.length() > 0) sb.append(File.pathSeparator);
                sb.append(s);
            }
            File opt = new File(dir, "opt");
            if (!opt.isDirectory()) opt.mkdirs();
            sEarlyLoader = new dalvik.system.DexClassLoader(
                    sb.toString(), opt.getAbsolutePath(), null, ctx.getClassLoader());
            probeSign("early-before", ctx);
            mountSignatureKiller(sEarlyLoader, ctx);
            probeSign("early-after", ctx);
        } catch (Throwable t) {
            Log.e(TAG, "early mount failed", t);
        }
    }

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
            ClassLoader cl = sEarlyLoader;
            if (cl != null) {
                Log.i(TAG, "reuse early loader (killer mounted in attachBaseContext)");
            } else {
                cl = new dalvik.system.DexClassLoader(
                        sb.toString(), opt.getAbsolutePath(), null, ctx.getClassLoader());
                // 【8.8.1 形态】killer 必须在加载器内无条件先挂，不能等 Guard 校验。
                // 8.9 曾把它挪到 Guard 之后，Guard 任一环失败就整链 return，killer 永不执行。
                probeSign("before", ctx);
                mountSignatureKiller(cl, ctx);
                probeSign("after", ctx);
            }
            // 框架 dex 内的 YqqsBoot 负责：Guard 校验 → 载荷装载 → overlay（失败不影响 killer）。
            try {
                Class<?> boot = Class.forName("com.starry.magic.yqqs.YqqsBoot", true, cl);
                boot.getMethod("bootstrap", Context.class).invoke(null, ctx);
            } catch (Throwable t) {
                Log.e(TAG, "framework bootstrap failed (killer already mounted)", t);
            }
            Log.i(TAG, "framework loaded dex=" + dexList.size());
        } catch (Throwable t) {
            Log.e(TAG, "bootstrap failed", t);
        }
    }

    /**
     * 挂 TapTap 签名 killer（与 8.8.1 的 Cargo.bootstrap 同位置、同语义）。
     *
     * KillerApplication193 的 <clinit> 才真正执行 killPM / killOpen：它把 PackageManager 读到的
     * 签名替换成烘焙进类里的官方证书。类加载（initialize=true）即触发，不需要再 new 实例。
     * 失败只记日志，不影响后续流程 —— 与 8.8.1 的 try/catch 语义一致。
     */
    /** 诊断探针：用两条主流路径各读一次签名 SHA-1，用于判定 killer 是否真的改变了返回值。 */
    private static void probeSign(String stage, Context ctx) {
        try {
            android.content.pm.PackageManager pm = ctx.getPackageManager();
            String pkg = ctx.getPackageName();
            // 路径1：GET_SIGNATURES(0x40) -> PackageInfo.signatures（tapad/sb 与 TapSignKit 都用这条）
            android.content.pm.PackageInfo i1 = pm.getPackageInfo(pkg, 0x40);
            String s1 = "null";
            if (i1 != null && i1.signatures != null && i1.signatures.length > 0) {
                java.security.MessageDigest md = java.security.MessageDigest.getInstance("SHA-1");
                byte[] dg = md.digest(i1.signatures[0].toByteArray());
                StringBuilder sb = new StringBuilder();
                for (byte b : dg) sb.append(String.format("%02X", b));
                s1 = sb.toString();
            }
            // 路径2：GET_SIGNING_CERTIFICATES(0x08000000) -> signingInfo
            String s2 = "na";
            try {
                android.content.pm.PackageInfo i2 = pm.getPackageInfo(pkg, 0x08000000);
                if (i2 != null && i2.signingInfo != null) {
                    android.content.pm.Signature[] arr = i2.signingInfo.getApkContentsSigners();
                    if (arr != null && arr.length > 0) {
                        java.security.MessageDigest md2 = java.security.MessageDigest.getInstance("SHA-1");
                        byte[] dg2 = md2.digest(arr[0].toByteArray());
                        StringBuilder sb2 = new StringBuilder();
                        for (byte b : dg2) sb2.append(String.format("%02X", b));
                        s2 = sb2.toString();
                    }
                }
            } catch (Throwable ignored) { }
            Log.i(TAG, "probe[" + stage + "] GET_SIGNATURES.sha1=" + s1 + " SIGNING_CERTS.sha1=" + s2);
        } catch (Throwable t) {
            Log.e(TAG, "probe[" + stage + "] failed", t);
        }
    }

    private static void mountSignatureKiller(ClassLoader cl, Context ctx) {
        // 与 8.8.1 的 Cargo.bootstrap 完全同路径：先 B0.a(ctx)，由它触发
        // KillerApplication193 的 <clinit> 完成 killPM/killOpen（日志 tag StarrySigKiller）。
        // 直接 forName(killer) 只是加载类，不保证 hook 装到游戏读签名的时机上；
        // 8.8.1 实测成功的路径就是 B0，所以这里以 B0 为准，killer 直挂作为兜底。
        boolean mounted = false;
        try {
            Class<?> b0 = Class.forName("com.starry.magic.o.B0", true, cl);
            b0.getMethod("a", Context.class).invoke(null, ctx);
            mounted = true;
            Log.i(TAG, "signature killer mounted via B0");
        } catch (Throwable t) {
            Log.w(TAG, "B0 mount failed, fallback to direct killer", t);
        }
        if (!mounted) {
            try {
                Class.forName("bin.mt.signature.KillerApplication193", true, cl);
                Log.i(TAG, "signature killer mounted");
            } catch (Throwable t) {
                Log.e(TAG, "signature killer mount failed", t);
            }
        }
    }

    /** 从自身 APK 的签名块读出 PPKD/XGYX cargo（整包 XOR 0xA5），解到 code_cache。 */
    private static boolean extract(String apkPath, File outDir) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apkPath, "r");
        try {
            long size = raf.length();
            // 标准 APK Signing Block 定位：EOCD -> 中央目录偏移 -> magic -> pairs
            // 尾部预留 64KB+22（EOCD 注释上限）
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
            // 在 [CD-2MB, CD) 区块内扫描自定义 pair id，命中后用其 len 字段取数据区。
            // （不依赖块头 size 字段的语义差异，实测更稳。）
            long regionStart = Math.max(0, cdOff - 2L * 1024 * 1024);
            int rlen = (int) (cdOff - regionStart);
            byte[] region = new byte[rlen];
            raf.seek(regionStart);
            raf.readFully(region);
            long valueOff = -1, valueLen = 0;
            for (int i = rlen - 4; i >= 0; i--) {
                boolean ppkd = (region[i] == 'P' && region[i+1] == 'P' && region[i+2] == 'K' && region[i+3] == 'D');
                boolean xgyx = (region[i] == 'X' && region[i+1] == 'G' && region[i+2] == 'Y' && region[i+3] == 'X');
                if (!ppkd && !xgyx) continue;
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
            // XGYX 容器头：magic(4) + version(2) + flags(2) + gameIdLen(1) + gameId(N) + count(2)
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
                // 上次运行留下的只读副本必须先放开权限再删：8.9 实测 chmod 后立即 delete 仍会
                // 留下只读文件，下一轮 FileOutputStream 报 EACCES(Permission denied)，
                // 整条引导链就此失败（日志见 YqqsCargo: bootstrap failed + ErrnoException）。
                if (f.exists()) {
                    try { f.setWritable(true); } catch (Throwable ignored) {}
                    try { android.system.Os.chmod(f.getAbsolutePath(), 0600); } catch (Throwable ignored) {}
                    if (!f.delete()) {
                        // 删不掉就退到临时名再写入，避免下轮再撞同一个只读副本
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