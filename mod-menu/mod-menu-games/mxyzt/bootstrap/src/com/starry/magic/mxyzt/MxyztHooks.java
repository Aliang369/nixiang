package com.starry.magic.mxyzt;

import android.util.Log;

/** 冒险与征途私有菜单状态桥：四项功能默认关闭/倍率1，仅由宿主门控后的状态写入。 */
public final class MxyztHooks {
    private static final String TAG = "Mxyzt";
    private static volatile int sKill = 0;
    private static volatile int sInv = 0;
    private static volatile int sFan = 1;
    private static volatile int sNoAd = 0;
    private static native void nativeSync(int kill, int inv, int fan, int noAd);

    private MxyztHooks() { }

    public static void applyState(int kill, int inv, int fan, int noAd) {
        sKill = kill != 0 ? 1 : 0;
        sInv = inv != 0 ? 1 : 0;
        sFan = Math.max(1, Math.min(5, fan));
        sNoAd = noAd != 0 ? 1 : 0;
        try {
            nativeSync(sKill, sInv, sFan, sNoAd);
        } catch (Throwable t) {
            Log.w(TAG, "nativeSync failed: " + t);
        }
    }

    public static void clearAll() {
        applyState(0, 0, 1, 0);
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }
}