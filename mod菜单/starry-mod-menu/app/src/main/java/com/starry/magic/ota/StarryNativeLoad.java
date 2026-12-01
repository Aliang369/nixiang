package com.starry.magic.ota;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * 统一加载 libstarry_magic —— **只走 APK / 系统随包路径**。
 *
 * <p>2026-11-21：OTA 热更体系整体下线（后台下发 / 客户端下载 / 载荷加载全部删除）。
 * 本类是唯一加载器，加载顺序：包内别名（游戏声明）→ APK lib 目录直连 → {@code System.loadLibrary}。
 */
public final class StarryNativeLoad {
    private static final String TAG = "StarryNativeLoad";
    private static final AtomicBoolean DONE = new AtomicBoolean(false);
    private static volatile String loadedPath = "";
    public static boolean isDone() {
        return DONE.get();
    }

    public static String loadedPath() {
        return loadedPath;
    }

    /**
     * 登记「so 已由包外/自带加载器用绝对路径加载完成」。
     *
     * <p>用于签名块 cargo 形态（so 解到 code_cache 后 {@code System.load(绝对路径)}）：
     * 该形态下 {@link #ensureLoaded} 的三条路径（包内别名 / APK lib 目录 / loadLibrary）
     * 必然都找不到 so —— 不登记就会在启动日志留下一条
     * {@code E loadLibrary starry_magic failed} 假故障（2026-12-01 蓝色星原实测）。
     * 仅登记状态与路径，不加载任何东西；不调用则行为与原先完全一致。
     */
    public static void markLoaded(String path) {
        loadedPath = path == null ? "" : path;
        DONE.set(true);
    }

    /**
     * SecShell APK cannot accept a new libstarry_magic.so entry. The surgical
     * package stores the statically-linked library under an existing x86-only
     * native entry instead; arm64 devices never load that entry through the
     * normal game path, so this alias keeps the APK single-file.
     *
     * <p>2026-11-11 框架收口：此前这里写死 {@code "com.qxjc.hxwjmlq".equals(pkg)}
     * ——单游戏包名进了框架公共类。改为由该游戏自己的
     * {@code games/<id>/GameHookImpl.usesPackagedSoAlias()} 声明，
     * 框架不再知道任何具体游戏。
     */
    private static boolean tryLoadPackagedAlias(Context ctx) {
        if (ctx == null) return false;
        boolean want;
        try {
            want = com.starry.magic.core.GameHooks.get().usesPackagedSoAlias();
        } catch (Throwable t) {
            return false;
        }
        if (!want) return false;
        String alias = "SecShell-x86";
        try {
            String declared = com.starry.magic.core.GameHooks.get().packagedSoAliasName();
            if (declared != null && !declared.isEmpty()) alias = declared;
        } catch (Throwable ignored) {
        }
        try {
            System.loadLibrary(alias);
            loadedPath = "loadLibrary(" + alias + ")";
            DONE.set(true);
            Log.i(TAG, "loaded packaged alias so via loadLibrary");
            try {
                com.starry.magic.bridge.ModBridge.runBridgeSelfTest();
            } catch (Throwable t) {
                Log.w(TAG, "bridge self test failed", t);
            }
            return true;
        } catch (UnsatisfiedLinkError e) {
            Log.w(TAG, "loadLibrary " + alias + " failed", e);
            return false;
        }
    }

    /**
     * 直接按 ApplicationInfo.nativeLibraryDir 加载包内 so。
     * <p>乐变 overlay 会给游戏换一个 ClassLoader，其 library_path 指向
     * {@code lebian/<pkg>-1/lib/arm64}；该目录只有乐变下发负载时才存在。
     * 无壳重建包把 so 放在 base.apk 的 lib 目录里，overlay 目录不存在时
     * {@code System.loadLibrary} 必然找不到 ⇒ 这里用绝对路径直连包内 lib 目录。
     */
    private static boolean loadFromNativeLibraryDir(Context ctx) {
        if (ctx == null) return false;
        try {
            String dir = ctx.getApplicationInfo().nativeLibraryDir;
            if (dir == null || dir.isEmpty()) return false;
            File so = new File(dir, "libstarry_magic.so");
            if (!so.isFile()) {
                Log.w(TAG, "apk lib dir has no libstarry_magic.so: " + dir);
                return false;
            }
            // 先按绝对路径把 libc++_shared 拉起来：本 so 的 DT_NEEDED 含 libc++_shared.so，
            // 且引用 __emutls_get_address（emutls 运行时在 libc++_shared 里）。
            // 乐变 overlay 的 ClassLoader 命名空间里没有 base APK 的 lib 目录时，
            // 直接 dlopen 本 so 会报 "cannot locate symbol __emutls_get_address"（2026-10-21 实测）。
            File cxx = new File(dir, "libc++_shared.so");
            if (cxx.isFile()) {
                try {
                    System.load(cxx.getAbsolutePath());
                    Log.i(TAG, "preloaded " + cxx.getAbsolutePath());
                } catch (Throwable t) {
                    Log.w(TAG, "preload libc++_shared failed: " + t);
                }
            }
            System.load(so.getAbsolutePath());
            loadedPath = so.getAbsolutePath();
            DONE.set(true);
            Log.i(TAG, "loaded apk lib-dir so: " + loadedPath);
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "load apk lib-dir so failed", t);
            return false;
        }
    }

    /**
     * @return true 已加载（本次或此前）
     */
    public static boolean ensureLoaded(Context ctx) {
        if (DONE.get()) return true;
        synchronized (StarryNativeLoad.class) {
            if (DONE.get()) return true;
            // 只走「包内别名 / 包内 lib 目录 / loadLibrary」三条路径（无任何 OTA 扫描）。
            if (tryLoadPackagedAlias(ctx)) return true;
            if (loadFromNativeLibraryDir(ctx)) return true;
            try {
                System.loadLibrary("starry_magic");
                loadedPath = "loadLibrary(starry_magic)";
                DONE.set(true);
                Log.i(TAG, "loaded apk so via loadLibrary");
                // 桥接自检：so 加载成功即跑（RegisterNatives 迁移配套，自测壳验证用）
                try {
                    com.starry.magic.bridge.ModBridge.runBridgeSelfTest();
                } catch (Throwable t) {
                    Log.w(TAG, "bridge self test failed", t);
                }
                return true;
            } catch (UnsatisfiedLinkError e) {
                Log.e(TAG, "loadLibrary starry_magic failed", e);
                return false;
            }
        }
    }
}
