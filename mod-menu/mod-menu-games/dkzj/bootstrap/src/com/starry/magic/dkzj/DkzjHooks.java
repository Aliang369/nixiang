package com.starry.magic.dkzj;

import android.util.Log;

/** 蛋壳战机菜单状态桥：攻击倍率 1-100（默认1）、上帝/偷盗/免广告开关（默认关）。 */
public final class DkzjHooks {
    private static final String TAG = "Dkzj";
    private static volatile int sAttack = 1;
    private static volatile int sGod = 0;
    private static volatile int sSteal = 0;
    private static volatile int sNoAds = 0;
    private static native void nativeSync(int attack, int god, int steal, int noAds);
    private static native void nativeGameReady();

    private DkzjHooks() { }

    public static void applyState(int attack, int god, int steal, int noAds) {
        sAttack = Math.max(1, Math.min(100, attack));
        sGod = god != 0 ? 1 : 0;
        sSteal = steal != 0 ? 1 : 0;
        sNoAds = noAds != 0 ? 1 : 0;
        syncNative();
    }

    public static void clearAll() {
        sAttack = 1; sGod = 0; sSteal = 0; sNoAds = 0;
        syncNative();
    }

    public static void notifyGameReady() {
        try { nativeGameReady(); } catch (Throwable ignored) { }
    }

    public static int getAttack() { return sAttack; }
    public static boolean getGod() { return sGod != 0; }
    public static boolean getSteal() { return sSteal != 0; }
    public static boolean getNoAds() { return sNoAds != 0; }

    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }

    private static void syncNative() {
        try { nativeSync(sAttack, sGod, sSteal, sNoAds); } catch (Throwable ignored) { }
    }
}
