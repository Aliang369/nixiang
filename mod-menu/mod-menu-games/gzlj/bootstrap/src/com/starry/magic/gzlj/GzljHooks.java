package com.starry.magic.gzlj;

import android.util.Log;

/** 两项菜单状态桥：attrVal=修改属性（1-999999），speed=全局变速（1-10）。 */
public final class GzljHooks {
    private static final String TAG = "Gzlj";
    private static volatile int sAttrVal = 9999;
    private static volatile int sSpeed = 1;
    private static native void nativeSync(int attrVal, int speed);

    private GzljHooks() { }

    public static void applyState(int attrVal, int speed) {
        sAttrVal = Math.max(1, Math.min(999999, attrVal));
        sSpeed = Math.max(1, Math.min(10, speed));
        try {
            nativeSync(sAttrVal, sSpeed);
        } catch (Throwable ignored) {
        }
    }

    public static void clearAll() {
        applyState(9999, 1);
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }
}
