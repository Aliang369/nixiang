package com.starry.magic.hlsd;

import android.util.Log;

/** 火力苏打菜单状态桥：追踪部位 0-6（0 关 / 1 胸 / 2 腹 / 3 腰胯 / 4 腿 / 5 头部 / 6 随机）、透视显敌 0/1。 */
public final class HlsdHooks {
    private static final String TAG = "Hlsd";
    private static volatile int sPart = 0;
    private static volatile int sEsp = 0;
    private static native void nativeSync(int part, int esp);

    private HlsdHooks() { }

    public static void applyState(int part, int esp) {
        sPart = Math.max(0, Math.min(6, part));
        sEsp = esp != 0 ? 1 : 0;
        syncNative();
    }

    public static void clearAll() {
        sPart = 0; sEsp = 0;
        syncNative();
    }

    public static int getPart() { return sPart; }
    public static boolean getEsp() { return sEsp != 0; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sPart, sEsp);
        } catch (Throwable ignored) {
        }
    }
}
