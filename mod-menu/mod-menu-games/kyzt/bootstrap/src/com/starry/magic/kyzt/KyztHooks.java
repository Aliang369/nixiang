package com.starry.magic.kyzt;

import android.util.Log;

/** 旷野征途私有菜单状态桥：只同步本游戏 7 项功能（4 个开关 + 3 个 +9999 动作），默认全部关闭。 */
public final class KyztHooks {
    private static final String TAG = "Kyzt";
    private static volatile int sSpeed = 0;
    private static volatile int sInv = 0;
    private static volatile int sDmg100 = 0;
    private static volatile int sNoAd = 0;

    private static native void nativeSync(int speed, int inv, int dmg100, int noAd);
    private static native void nativeGrant(int kind);

    private KyztHooks() { }

    public static void applyState(int speed, int inv, int dmg100, int noAd) {
        sSpeed = bit(speed);
        sInv = bit(inv);
        sDmg100 = bit(dmg100);
        sNoAd = bit(noAd);
        try {
            nativeSync(sSpeed, sInv, sDmg100, sNoAd);
        } catch (Throwable ignored) { }
    }

    public static void clearAll() {
        applyState(0, 0, 0, 0);
    }

    /** kind: 1=金币 2=钻石 3=积分（与旧契约 feat 1/2/3 对应）。 */
    public static void grant(int kind) {
        if (kind < 1 || kind > 3) return;
        try {
            nativeGrant(kind);
        } catch (Throwable ignored) { }
    }

    private static int bit(int v) { return v != 0 ? 1 : 0; }

    public static int getSpeed() { return sSpeed; }
    public static int getInv() { return sInv; }
    public static int getDmg100() { return sDmg100; }
    public static int getNoAd() { return sNoAd; }

    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }
}
