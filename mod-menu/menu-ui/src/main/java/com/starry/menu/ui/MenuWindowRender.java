package com.starry.menu.ui;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.content.ContextWrapper;
import android.util.Log;
import android.view.Window;
import android.view.WindowManager;

/**
 * 菜单窗口渲染防护（跨游戏模板级权威实现）：
 * 官方游戏若在 Activity Manifest 写 android:hardwareAccelerated="false"，窗口默认软件渲染，
 * 挂在 DecorView 上的自绘菜单每帧在主线程 CPU 光栅化而掉帧（圣翼传说、霓虹深渊2 实测同因）。
 * 由 MenuController 构造时自动 install，在游戏窗口 addView 前补 FLAG_HARDWARE_ACCELERATED；
 * 只补缺失标志，与各游戏存量私有 enableHwAccel 幂等共存、互不冲突，不改 UI 布局与交互。
 */
public final class MenuWindowRender {
    private static final String TAG = "StarryMenuRender";
    private static Application sInstalledApp;

    private MenuWindowRender() { }

    /** 确保指定 Activity 窗口开启硬件加速（缺标志才补，幂等）。 */
    public static void ensureHardwareAccelerated(Activity activity) {
        if (activity == null) return;
        try {
            Window w = activity.getWindow();
            if (w == null) return;
            if ((w.getAttributes().flags & WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED) == 0) {
                w.addFlags(WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED);
                boolean appHw = (activity.getApplicationInfo().flags
                        & android.content.pm.ApplicationInfo.FLAG_HARDWARE_ACCELERATED) != 0;
                Log.i(TAG, "hw accel flag set on " + activity.getClass().getSimpleName() + " appHw=" + appHw);
            }
        } catch (Throwable t) {
            Log.w(TAG, "hw accel flag failed: " + t);
        }
    }

    /** 在 Application 生命周期注册硬件加速兜底（每进程一次；兼容 ContextWrapper 包装上下文）。 */
    public static synchronized void install(Context context) {
        Application app = findApplication(context);
        if (app == null || sInstalledApp == app) return;
        sInstalledApp = app;
        app.registerActivityLifecycleCallbacks(new Application.ActivityLifecycleCallbacks() {
            @Override public void onActivityCreated(Activity activity, android.os.Bundle savedInstanceState) {
                ensureHardwareAccelerated(activity);
            }
            @Override public void onActivityStarted(Activity activity) { ensureHardwareAccelerated(activity); }
            @Override public void onActivityResumed(Activity activity) { }
            @Override public void onActivityPaused(Activity activity) { }
            @Override public void onActivityStopped(Activity activity) { }
            @Override public void onActivitySaveInstanceState(Activity activity, android.os.Bundle outState) { }
            @Override public void onActivityDestroyed(Activity activity) { }
        });
        Log.i(TAG, "menu window hw accel lifecycle installed");
    }

    private static Application findApplication(Context context) {
        if (context == null) return null;
        Context appCtx = context.getApplicationContext();
        if (appCtx instanceof Application) return (Application) appCtx;
        Context cur = context;
        while (cur != null) {
            if (cur instanceof Application) return (Application) cur;
            if (!(cur instanceof ContextWrapper)) return null;
            cur = ((ContextWrapper) cur).getBaseContext();
        }
        return null;
    }
}
