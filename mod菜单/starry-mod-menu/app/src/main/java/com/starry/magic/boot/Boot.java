package com.starry.magic.boot;

import android.content.Context;
import android.util.Log;

/**
 * 引导入口：由游戏 dex 里的一段引导 smali 反射调用（{@code Boot.start(app)}）。
 *
 * <p>为什么需要它：ACE（libtprt）禁止改动 zip 布局（新增条目 / 改压缩长度 / 改 CD 偏移
 * 一律 SIGSEGV），框架类因此不能并进游戏主 dex（会撑爆「等长」预算），只能以
 * {@code assets/starry/framework.dex} 形式附带，由主 dex 里的引导代码用
 * {@code DexClassLoader} 装载后再反射本类。
 *
 * <p>so 同样进不了 {@code lib/}（新增条目必死），只能等长替换进游戏内一个从未被加载的
 * 槽位（由各游戏 {@code GameHook.packagedSoAliasName()} 声明），这里直接按别名加载。
 */
public final class Boot {

    private static final String TAG = "StarryBoot";
    private static volatile boolean sStarted;

    private Boot() {}

    /** 兼容旧引导（无别名）。 */
    public static void start(Context ctx) {
        start(ctx, null);
    }

    /**
     * 引导入口：加载槽位 so → 起菜单服务。任何异常都只记日志，绝不让游戏崩。
     *
     * @param soAlias 游戏内被替换的 so 槽位名（由改包脚本写入引导代码，框架本身不含任何具体游戏名）；
     *                null 时退回 SPI 声明 / {@code starry_magic}。
     */
    public static void start(Context ctx, String soAlias) {
        if (ctx == null) return;
        if (sStarted) {
            Log.i(TAG, "boot skipped: already started");
            return;
        }
        sStarted = true;
        Log.i(TAG, "boot start pkg=" + ctx.getPackageName());
        String alias = soAlias;
        if (alias == null || alias.isEmpty()) {
            alias = "starry_magic";
            try {
                alias = com.starry.magic.core.GameHooks.get().packagedSoAliasName();
            } catch (Throwable ignored) {
            }
        }
        // 注意：本方法跑在 DexClassLoader 里，loadLibrary 只会搜 /system/lib64，
        // 必须用 ApplicationInfo.nativeLibraryDir 的绝对路径 System.load。
        boolean loaded = false;
        try {
            String dir = ctx.getApplicationInfo().nativeLibraryDir;
            java.io.File so = new java.io.File(dir, "lib" + alias + ".so");
            if (so.isFile()) {
                System.load(so.getAbsolutePath());
                loaded = true;
                Log.i(TAG, "native loaded: " + so.getAbsolutePath());
            } else {
                Log.w(TAG, "alias slot missing: " + so.getAbsolutePath());
            }
        } catch (Throwable t) {
            Log.e(TAG, "System.load(alias) failed", t);
        }
        if (!loaded) {
            try {
                System.loadLibrary(alias);
                loaded = true;
                Log.i(TAG, "native loaded via loadLibrary: " + alias);
            } catch (Throwable t) {
                Log.e(TAG, "loadLibrary(" + alias + ") failed", t);
            }
        }
        // manifest 里声明的 MenuService 由系统用 app ClassLoader 实例化，只认 base.apk 的 dex，
        // 必须先把 framework.dex 挂进 PathClassLoader（等价 MultiDex.install），否则起服务即
        // ClassNotFoundException → 进程崩。
        boolean attached = attachFrameworkDex(ctx);
        if (!attached) {
            Log.w(TAG, "framework.dex not attached to app classloader; skip MenuService");
            return;
        }
        try {
            com.starry.magic.menu.MenuService.start(ctx);
            Log.i(TAG, "MenuService.start ok");
        } catch (Throwable t) {
            Log.e(TAG, "MenuService.start failed", t);
        }
    }

    /** 把 assets 里解出的 framework.dex 追加进 app 的 BaseDexClassLoader。 */
    private static boolean attachFrameworkDex(Context ctx) {
        try {
            java.io.File dex = new java.io.File(ctx.getDir("starry", 0), "framework.dex");
            if (!dex.isFile()) return false;
            ClassLoader cl = ctx.getClassLoader();
            java.lang.reflect.Field f = Class.forName("dalvik.system.BaseDexClassLoader")
                    .getDeclaredField("pathList");
            f.setAccessible(true);
            Object pathList = f.get(cl);
            if (pathList == null) return false;
            java.lang.reflect.Method add = pathList.getClass()
                    .getDeclaredMethod("addDexPath", String.class, java.io.File.class);
            add.setAccessible(true);
            add.invoke(pathList, dex.getAbsolutePath(), null);
            Log.i(TAG, "framework.dex attached to app classloader");
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "attachFrameworkDex failed", t);
            return false;
        }
    }
}
