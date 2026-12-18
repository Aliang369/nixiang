package com.starry.menu.host.guard;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;

/** 替换明文 SharedPreferences 的加密文件缓存（12 层 native 格式，按 scope 隔离）。 */
public final class GuardCacheStore {
    private static final String TAG = "StarryGuard";
    private static final String DIR = "guard";

    private GuardCacheStore() { }

    private static File fileFor(Context context, String scope) {
        File dir = new File(context.getApplicationContext().getFilesDir(), DIR);
        if (!dir.exists()) dir.mkdirs();
        String safe = scope == null ? "default" : scope.replaceAll("[^A-Za-z0-9._-]", "_");
        return new File(dir, safe + ".bin");
    }

    public static synchronized String readString(Context context, String scope) {
        try {
            File f = fileFor(context, scope);
            if (!f.exists()) return null;
            byte[] blob = readAll(f);
            byte[] plain = GuardRuntime.decryptCache(scope, blob);
            if (plain == null) return null;
            return GuardRuntime.fromUtf8(plain);
        } catch (Throwable t) {
            Log.e(TAG, "cache read failed scope=" + scope, t);
            return null;
        }
    }

    public static synchronized boolean writeString(Context context, String scope, String value) {
        try {
            byte[] plain = GuardRuntime.utf8(value == null ? "" : value);
            byte[] blob = GuardRuntime.encryptCache(scope, plain);
            if (blob == null) return false;
            File f = fileFor(context, scope);
            File tmp = new File(f.getParentFile(), f.getName() + ".tmp");
            FileOutputStream out = new FileOutputStream(tmp);
            try {
                out.write(blob);
                out.getFD().sync();
            } finally {
                try { out.close(); } catch (Throwable ignored) { }
            }
            if (f.exists()) f.delete();
            if (!tmp.renameTo(f)) {
                Log.e(TAG, "cache rename failed scope=" + scope);
                return false;
            }
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "cache write failed scope=" + scope, t);
            return false;
        }
    }

    public static synchronized void clear(Context context, String scope) {
        try {
            File f = fileFor(context, scope);
            if (f.exists()) f.delete();
        } catch (Throwable ignored) { }
    }

    private static byte[] readAll(File f) throws Exception {
        FileInputStream in = new FileInputStream(f);
        try {
            long len = f.length();
            if (len <= 0 || len > 4 * 1024 * 1024) return new byte[0];
            byte[] buf = new byte[(int) len];
            int off = 0;
            while (off < buf.length) {
                int n = in.read(buf, off, buf.length - off);
                if (n < 0) break;
                off += n;
            }
            if (off == buf.length) return buf;
            byte[] out = new byte[off];
            System.arraycopy(buf, 0, out, 0, off);
            return out;
        } finally {
            try { in.close(); } catch (Throwable ignored) { }
        }
    }
}
