package com.starry.magic.hzsj;

import android.util.Log;

/** 魂坠深境私有菜单状态桥：六项功能全部默认关闭，仅由宿主门控后的状态写入。 */
public final class HzsjHooks {
    private static final String TAG = "Hzsj";
    private static volatile int sSeckill = 0;
    private static volatile int sInvincible = 0;
    private static volatile int sInfCard = 0;
    private static volatile int sInfCoin = 0;
    private static volatile int sInfCrystal = 0;
    private static volatile int sAutoWin = 0;

    private static native void nativeSync(int seckill, int invincible, int infCard, int infCoin, int infCrystal, int autoWin);

    private HzsjHooks() { }

    public static void applyState(int seckill, int invincible, int infCard, int infCoin, int infCrystal, int autoWin) {
        sSeckill = bit(seckill);
        sInvincible = bit(invincible);
        sInfCard = bit(infCard);
        sInfCoin = bit(infCoin);
        sInfCrystal = bit(infCrystal);
        sAutoWin = bit(autoWin);
        try {
            nativeSync(sSeckill, sInvincible, sInfCard, sInfCoin, sInfCrystal, sAutoWin);
        } catch (Throwable ignored) { }
    }

    public static void clearAll() {
        applyState(0, 0, 0, 0, 0, 0);
    }

    public static void logStatus(String message) {
        Log.i(TAG, message == null ? "" : message);
    }

    private static int bit(int value) { return value != 0 ? 1 : 0; }
}
