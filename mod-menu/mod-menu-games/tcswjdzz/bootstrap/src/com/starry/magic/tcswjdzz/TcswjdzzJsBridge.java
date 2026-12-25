package com.starry.magic.tcswjdzz;

import android.app.Activity;
import android.util.Log;

import java.lang.reflect.Field;
import java.lang.reflect.Method;

/** 在 Cocos 游戏线程执行 JS；失败只打日志，不影响游戏。 */
public final class TcswjdzzJsBridge {
    private static final String TAG = "TcswjdzzJsBridge";
    private TcswjdzzJsBridge() { }

    public static void evalOnGLThread(final String js) {
        if (js == null || js.isEmpty()) return;
        try {
            final Method evalString = findEvalString();
            if (evalString == null) return;
            Runnable task = new Runnable() {
                @Override public void run() {
                    try { evalString.invoke(null, js); } catch (Throwable t) { Log.w(TAG, "eval failed: " + t); }
                }
            };
            if (runOnGameThread(task)) return;
            Activity cur = getCurrentActivity();
            if (cur != null) task.run();
        } catch (Throwable t) {
            Log.w(TAG, "evalOnGLThread failed: " + t);
        }
    }

    private static Method findEvalString() {
        String[] classes = {
                "com.cocos.lib.CocosJavascriptJavaBridge",
                "org.cocos2dx.lib.Cocos2dxJavascriptJavaBridge",
        };
        for (String name : classes) {
            try { return Class.forName(name).getMethod("evalString", String.class); } catch (Throwable ignored) { }
        }
        return null;
    }

    private static boolean runOnGameThread(Runnable task) {
        try {
            Class<?> helper = Class.forName("com.cocos.lib.CocosHelper");
            Method m = helper.getMethod("runOnGameThread", Runnable.class);
            m.invoke(null, task);
            return true;
        } catch (Throwable ignored) { }
        try {
            Object activity = findLegacyAppActivity();
            if (activity != null) {
                Method runOnGL = activity.getClass().getMethod("runOnGLThread", Runnable.class);
                runOnGL.invoke(activity, task);
                return true;
            }
        } catch (Throwable ignored) { }
        return false;
    }

    private static Object findLegacyAppActivity() throws Exception {
        try {
            Class<?> actCls = Class.forName("org.cocos2dx.javascript.AppActivity");
            Field appField = actCls.getField("app");
            Object app = appField.get(null);
            if (app != null) return app;
            Activity a = getCurrentActivity();
            if (a != null && actCls.isInstance(a)) return a;
        } catch (Throwable ignored) { }
        Activity cur = getCurrentActivity();
        if (cur != null) {
            try {
                Class<?> cocosAct = Class.forName("org.cocos2dx.lib.Cocos2dxActivity");
                if (cocosAct.isInstance(cur)) return cur;
            } catch (Throwable ignored) { }
        }
        return null;
    }

    private static Activity getCurrentActivity() {
        try {
            Class<?> at = Class.forName("android.app.ActivityThread");
            Object thread = at.getMethod("currentActivityThread").invoke(null);
            Field f = at.getDeclaredField("mActivities");
            f.setAccessible(true);
            Object mActivities = f.get(thread);
            if (mActivities instanceof java.util.Map) {
                for (Object rh : ((java.util.Map<?, ?>) mActivities).values()) {
                    Class<?> rhCls = rh.getClass();
                    Field paused = rhCls.getDeclaredField("paused");
                    paused.setAccessible(true);
                    if (paused.getBoolean(rh)) continue;
                    Field activity = rhCls.getDeclaredField("activity");
                    activity.setAccessible(true);
                    Object act = activity.get(rh);
                    if (act instanceof Activity) return (Activity) act;
                }
            }
        } catch (Throwable ignored) { }
        return null;
    }
}
