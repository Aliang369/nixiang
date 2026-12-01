package com.starry.magic.boot;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.content.ContextWrapper;
import android.os.Bundle;
import android.util.Log;

import java.lang.reflect.Method;

/**
 * 载具入口（蓝色星原专用，由游戏 classes.dex 里的 Cargo 反射调用）。
 *
 * <p>与 {@link Boot} 的区别：本类不依赖 Manifest 里的 Service/Provider，也不往 app
 * ClassLoader 里挂 dex —— 菜单宿主直接拿当前 Activity，走 TYPE_APPLICATION 挂窗
 * （官方清单没有 SYSTEM_ALERT_WINDOW，也禁止改 Manifest）。
 *
 * <p>调用契约：{@code start(Context, String dir)}；dir = code_cache/starry，
 * 里面是签名块解出来的 libstarry_magic.so。
 */
public final class CargoBoot {

    private static final String TAG = "StarryCargoBoot";
    private static volatile boolean sStarted;
    private static Object sMenu;
    private static boolean sMenuFailed;

    private CargoBoot() {}

    public static void start(Context ctx, String dir) {
        if (ctx == null || sStarted) return;
        sStarted = true;
        final Context app = ctx.getApplicationContext() != null ? ctx.getApplicationContext() : ctx;

        String soPath = dir + "/libstarry_magic.so";
        boolean loaded = false;
        try {
            System.load(soPath);
            loaded = true;
            Log.i(TAG, "native loaded: " + soPath);
            // 登记给统一加载器：避免其在 ensureLoaded 的三条包内路径里空转并打 E 级假故障
            com.starry.magic.ota.StarryNativeLoad.markLoaded(soPath);
        } catch (Throwable t) {
            Log.e(TAG, "System.load failed: " + soPath, t);
        }
        if (loaded) {
            try {
                com.starry.magic.bridge.ModBridge.nativeInit(app);
                Log.i(TAG, "ModBridge.nativeInit ok");
            } catch (Throwable t) {
                Log.e(TAG, "nativeInit failed", t);
            }
        }

        if (app instanceof Application) {
            ((Application) app).registerActivityLifecycleCallbacks(new Application.ActivityLifecycleCallbacks() {
                public void onActivityCreated(Activity a, Bundle b) {}
                public void onActivityStarted(Activity a) {}
                public void onActivityResumed(Activity a) { attachMenu(a); }
                public void onActivityPaused(Activity a) {}
                public void onActivityStopped(Activity a) {}
                public void onActivitySaveInstanceState(Activity a, Bundle b) {}
                public void onActivityDestroyed(Activity a) {}
            });
            Log.i(TAG, "lifecycle registered");
        }
        Log.i(TAG, "start done dir=" + dir);
    }

    /** 免 Manifest 的菜单宿主：反射建 MenuService 实例并 attach 到 application context。 */
    private static synchronized void attachMenu(Activity a) {
        if (a == null || sMenuFailed) return;
        try {
            if (sMenu == null) {
                Class<?> cls = Class.forName("com.starry.magic.menu.MenuService");
                Object svc = cls.newInstance();
                Method attach = ContextWrapper.class.getDeclaredMethod("attachBaseContext", Context.class);
                attach.setAccessible(true);
                attach.invoke(svc, a.getApplicationContext());
                cls.getMethod("onCreate").invoke(svc);
                sMenu = svc;
                Log.i(TAG, "menu service instantiated without manifest");
            }
            Class<?> cls = sMenu.getClass();
            // MenuService 没有 onActivityResumed(Activity)；正确入口是静态 notifyHostResumed(Activity)
            cls.getMethod("notifyHostResumed", Activity.class).invoke(null, a);
            Log.i(TAG, "menu attached on " + a.getClass().getName());
        } catch (Throwable t) {
            sMenuFailed = true;
            Log.e(TAG, "attachMenu failed", t);
        }
    }
}
