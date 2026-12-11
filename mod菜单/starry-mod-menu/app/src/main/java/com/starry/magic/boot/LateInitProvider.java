package com.starry.magic.boot;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.SystemClock;
import android.util.Log;

import java.io.BufferedReader;
import java.io.FileReader;

/**
 * 延迟初始化入口（二重螺旋 x86/houdini 专用）。
 *
 * <p>不能只按固定秒数延迟：如果 {@code System.load(libstarry_magic.so)} 落在
 * UE4/houdini 初始化窗口内，UE4 会在 FOutputDevice::LogfImpl / FMallocBinned2
 * 处 SIGSEGV。必须先确认 libUE4.so 已映射，再等一段稳定期，最后才加载 so。
 *
 * <p>本 Provider 自身不触碰 native/框架类；加载和 MenuService 都用反射在
 * 后台线程完成，避免类初始化被提前触发。
 */
public final class LateInitProvider extends ContentProvider {
    private static final String TAG = "StarryLateInit";
    private static final long INITIAL_DELAY_MS = 10000L;
    private static final long POLL_MS = 1000L;
    private static final long MAP_TIMEOUT_MS = 180000L;
    private static final long POST_MAP_GRACE_MS = 30000L;

    private static volatile boolean sStarted;

    private static boolean isMainProcess(Context ctx) {
        if (ctx == null) return false;
        String pkg = ctx.getPackageName();
        if (pkg == null || pkg.isEmpty()) return false;
        String proc = null;
        if (Build.VERSION.SDK_INT >= 28) {
            try {
                proc = android.app.Application.getProcessName();
            } catch (Throwable ignored) {
            }
        }
        if (proc == null || proc.isEmpty()) {
            try {
                Class<?> at = Class.forName("android.app.ActivityThread");
                Object n = at.getDeclaredMethod("currentProcessName").invoke(null);
                if (n instanceof String) proc = (String) n;
            } catch (Throwable ignored) {
            }
        }
        return pkg.equals(proc);
    }

    private static boolean hasLibUe4() {
        BufferedReader r = null;
        try {
            r = new BufferedReader(new FileReader("/proc/self/maps"));
            String line;
            while ((line = r.readLine()) != null) {
                if (line.contains("libUE4.so")) return true;
            }
        } catch (Throwable t) {
            Log.w(TAG, "read maps failed", t);
        } finally {
            if (r != null) {
                try {
                    r.close();
                } catch (Throwable ignored) {
                }
            }
        }
        return false;
    }

    @Override
    public boolean onCreate() {
        try {
            Context holder = getContext();
            if (holder == null) return true;
            Context app = holder.getApplicationContext();
            if (app == null) app = holder;
            if (!isMainProcess(app)) {
                Log.i(TAG, "skip secondary process");
                return true;
            }
            if (sStarted) {
                Log.i(TAG, "already started");
                return true;
            }
            sStarted = true;
            final Context target = app;
            Thread t = new Thread(() -> runLoader(target), "StarryLateLoader");
            t.setDaemon(true);
            t.start();
            Log.i(TAG, "loader thread started");
        } catch (Throwable t) {
            Log.e(TAG, "schedule failed", t);
        }
        return true;
    }

    private static void runLoader(Context ctx) {
        try {
            Thread.sleep(INITIAL_DELAY_MS);
            long start = SystemClock.elapsedRealtime();
            boolean mapped = false;
            while (SystemClock.elapsedRealtime() - start < MAP_TIMEOUT_MS) {
                if (hasLibUe4()) {
                    mapped = true;
                    break;
                }
                Thread.sleep(POLL_MS);
            }
            if (!mapped) {
                Log.w(TAG, "libUE4.so not mapped within " + MAP_TIMEOUT_MS
                        + "ms; skip native load");
                return;
            }
            Log.i(TAG, "libUE4 mapped; grace=" + POST_MAP_GRACE_MS + "ms");
            Thread.sleep(POST_MAP_GRACE_MS);
            if (!hasLibUe4()) {
                Log.w(TAG, "libUE4 disappeared before load; skip");
                return;
            }
            runDelayed(ctx);
        } catch (InterruptedException ie) {
            Log.w(TAG, "loader interrupted");
        } catch (Throwable t) {
            Log.e(TAG, "loader failed", t);
        }
    }

    private static void runDelayed(Context ctx) {
        try {
            Class<?> load = Class.forName("com.starry.magic.ota.StarryNativeLoad");
            Object loaded = load.getMethod("ensureLoaded", Context.class).invoke(null, ctx);
            String path = "";
            try {
                Object p = load.getMethod("loadedPath").invoke(null);
                if (p instanceof String) path = (String) p;
            } catch (Throwable ignored) {
            }
            Log.i(TAG, "delayed ensureLoaded=" + loaded + " path=" + path);
            try {
                Class<?> bridge = Class.forName("com.starry.magic.bridge.ModBridge");
                bridge.getMethod("setApkPath", Context.class).invoke(null, ctx);
                Log.i(TAG, "delayed setApkPath ok");
            } catch (Throwable t) {
                Log.w(TAG, "delayed setApkPath failed", t);
            }
            Class<?> menu = Class.forName("com.starry.magic.menu.MenuService");
            menu.getMethod("start", Context.class).invoke(null, ctx);
            Log.i(TAG, "delayed MenuService.start ok");
        } catch (Throwable t) {
            Log.e(TAG, "delayed init failed", t);
        }
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection,
                        String[] selectionArgs, String sortOrder) {
        return null;
    }

    @Override
    public String getType(Uri uri) {
        return null;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
