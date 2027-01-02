package com.starry.magic.xdzj;

import android.util.Log;

/** 现代战舰私有菜单状态桥：仅「快速装填」开关，默认关闭。 */
public final class XdzjHooks {
    private static final String TAG = "Xdzj";
    private static volatile int sFastReload = 0;
    private static native void nativeSync(int fastReload);
    private static native void nativeGameReady();

    private XdzjHooks() { }

    public static void applyState(int fastReload) {
        sFastReload = fastReload != 0 ? 1 : 0;
        try {
            nativeSync(sFastReload);
        } catch (Throwable t) {
            Log.w(TAG, "nativeSync failed: " + t);
        }
    }

    public static void clearAll() {
        applyState(0);
    }

    public static void notifyGameReady() {
        try {
            nativeGameReady();
        } catch (Throwable ignored) {
        }
    }
}
