package com.starry.magic.mhdldj;

import android.util.Log;

/** 蛮荒大陆私有菜单状态桥：仅同步无限泰拉与无限神月盲盒。 */
public final class MhdlDjHooks {
    private static final String TAG = "MhdlDj";
    private static native void nativeSync(int tera, int box);
    private static native void nativeTick();

    private MhdlDjHooks() { }

    public static void applyState(int tera, int box) {
        int t = tera != 0 ? 1 : 0;
        int b = box != 0 ? 1 : 0;
        try {
            nativeSync(t, b);
        } catch (Throwable ex) {
            Log.w(TAG, "nativeSync failed: " + ex);
        }
    }

    public static void clearAll() {
        applyState(0, 0);
    }

    public static void tick() {
        try {
            nativeTick();
        } catch (Throwable ex) {
            Log.w(TAG, "nativeTick failed: " + ex);
        }
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }
}