package com.starry.boot;

import android.content.Context;
import android.content.Intent;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

/**
 * 流放地牢 1.0 · 星光引导（PathCL 注入 + 预载 so + 起菜单 + 延迟删载荷）
 *  Android 14+：addDexPath 前必须把 dex 置为只读，否则 "Attempt to load writable dex file"
 */
public final class Strap {
    private static volatile boolean sDone;
    private static File sLog;
    private static final String MENU_SVC = "com.starry.magic.menu.MenuService";

    public static void go(Context ctx) {
        if (sDone) return;
        sDone = true;
        try {
            final File dir = new File(ctx.getCodeCacheDir(), "s");
            if (!dir.isDirectory() && !dir.mkdirs()) return;
            sLog = new File(dir, "log.txt");
            mark("enter");
            final File dex = new File(dir, "starry.dex");
            final File cxx = new File(dir, "libc++_shared.so");
            final File so = new File(dir, "libstarry_magic.so");
            copy(ctx, "starry/starry.dex", dex);
            copy(ctx, "starry/libc++_shared.so", cxx);
            copy(ctx, "starry/libstarry_magic.so", so);
            dex.setReadOnly();
            mark("payload dex=" + dex.length() + " so=" + so.length());

            mark("exempt=" + exempt());
            Object pl = pathList(ctx);
            mark("addDexPath=" + tryAdd(pl, dex) + " visible=" + canSee(ctx));
            if (!canSee(ctx)) { mark("abort: PathCL no MenuService"); return; }

            try { System.load(cxx.getAbsolutePath()); mark("load cxx ok"); }
            catch (Throwable t) { mark("load cxx EX " + t); }
            try { System.load(so.getAbsolutePath()); mark("load so ok"); }
            catch (Throwable t) { mark("load so EX " + t); }

            try {
                Intent i = new Intent();
                i.setClassName(ctx.getPackageName(), MENU_SVC);
                ctx.startService(i);
                mark("startService ok");
            } catch (Throwable t) {
                mark("startService EX " + t);
            }

            gameHook(ctx);

            new Thread(new Runnable() {
                public void run() {
                    try { Thread.sleep(8000); } catch (Throwable ignored) { }
                    try { so.delete(); cxx.delete(); dex.delete(); mark("payload deleted"); }
                    catch (Throwable ignored) { }
                }
            }).start();
        } catch (Throwable t) {
            mark("EX " + t);
        }
    }

    /**
     * 本包没有 Application / Provider 入口（菜单 dex 由本类后置加载），
     * 所以 SPI（com.starry.magic.games.{game_id}.GameHookImpl）得在这里显式拉一次。
     * 纯反射、无游戏名——框架语义不变，只是补上「宿主的生命周期回调」。
     */
    private static void gameHook(Context ctx) {
        try {
            if (!(ctx instanceof android.app.Activity)) { mark("gamehook skip(not activity)"); return; }
            ClassLoader cl = ctx.getClassLoader();
            Class<?> gh = Class.forName("com.starry.magic.core.GameHooks", true, cl);
            Object h = gh.getMethod("get").invoke(null);
            if (h == null) { mark("gamehook null"); return; }
            Class<?> gi = Class.forName("com.starry.magic.core.GameHook", true, cl);
            Class<?> actCls = Class.forName("android.app.Activity");
            gi.getMethod("onActivityPreCreated", actCls).invoke(h, ctx);
            gi.getMethod("onActivityCreated", actCls).invoke(h, ctx);
            mark("gamehook ok " + h.getClass().getName());
        } catch (Throwable t) {
            mark("gamehook EX " + t);
        }
    }

    private static void mark(String s) {
        try { FileOutputStream o = new FileOutputStream(sLog, true); o.write((s + "\n").getBytes("UTF-8")); o.close(); }
        catch (Throwable ignored) { }
    }

    private static Object pathList(Context ctx) {
        try {
            Field f = Class.forName("dalvik.system.BaseDexClassLoader").getDeclaredField("pathList");
            f.setAccessible(true);
            return f.get(ctx.getClassLoader());
        } catch (Throwable t) { mark("pathListEX " + t); return null; }
    }

    private static boolean tryAdd(Object pl, File dex) {
        if (pl == null) return false;
        try {
            Method m = pl.getClass().getDeclaredMethod("addDexPath", String.class, File.class);
            m.setAccessible(true);
            m.invoke(pl, dex.getAbsolutePath(), dex.getParentFile());
            return true;
        } catch (Throwable t) { mark("addEX " + t); return false; }
    }

    private static boolean canSee(Context ctx) {
        try { Class.forName(MENU_SVC, false, ctx.getClassLoader()); return true; }
        catch (Throwable t) { return false; }
    }

    private static boolean exempt() {
        try {
            Class<?> vm = Class.forName("dalvik.system.VMRuntime");
            Method gr = vm.getDeclaredMethod("getRuntime");
            gr.setAccessible(true);
            Object rt = gr.invoke(null);
            Method se = vm.getDeclaredMethod("setHiddenApiExemptions", String[].class);
            se.setAccessible(true);
            se.invoke(rt, (Object) new String[]{"L"});
            return true;
        } catch (Throwable t) { mark("exemptEX " + t); return false; }
    }

    private static void copy(Context ctx, String asset, File dst) throws Exception {
        InputStream in = ctx.getAssets().open(asset);
        FileOutputStream out = new FileOutputStream(dst);
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        out.close(); in.close();
    }
}
