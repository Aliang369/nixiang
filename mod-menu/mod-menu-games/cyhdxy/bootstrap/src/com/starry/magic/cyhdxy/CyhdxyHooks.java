package com.starry.magic.cyhdxy;

import android.util.Log;

/** 苍翼菜单状态桥：dmg=百倍伤害(1-100)，inv=玩家无敌，infMp=无限蓝，infCd=无限冷却，atk=攻速(1-10)，move=移速(1-5)，full=全屏攻击，dp=无限兑换点。 */
public final class CyhdxyHooks {
    private static final String TAG = "Cyhdxy";
    private static volatile int sDmg = 1;
    private static volatile int sInv = 0;
    private static volatile int sInfMp = 0;
    private static volatile int sInfCd = 0;
    private static volatile int sAtkSpeed = 1;
    private static volatile int sMoveSpeed = 1;
    private static volatile int sFullScreen = 0;
    private static volatile int sInfiniteDataPoint = 0;
    private static native void nativeSync(int dmg, int inv, int infMp, int infCd, int atkSpeed, int moveSpeed, int fullScreen, int infiniteDataPoint);

    private CyhdxyHooks() { }

    public static void applyState(int dmg, int inv, int infMp, int infCd, int atkSpeed, int moveSpeed, int fullScreen, int infiniteDataPoint) {
        int d = Math.max(1, Math.min(100, dmg));
        int a = Math.max(1, Math.min(10, atkSpeed));
        int m = Math.max(1, Math.min(5, moveSpeed));
        sDmg = d;
        sInv = inv != 0 ? 1 : 0;
        sInfMp = infMp != 0 ? 1 : 0;
        sInfCd = infCd != 0 ? 1 : 0;
        sAtkSpeed = a;
        sMoveSpeed = m;
        sFullScreen = fullScreen != 0 ? 1 : 0;
        sInfiniteDataPoint = infiniteDataPoint != 0 ? 1 : 0;
        syncNative();
    }

    /** 菜单宿主关闭时回到中性状态：滑条=1，开关=关。 */
    public static void clearAll() {
        sDmg = 1; sInv = 0; sInfMp = 0; sInfCd = 0; sAtkSpeed = 1; sMoveSpeed = 1; sFullScreen = 0; sInfiniteDataPoint = 0;
        syncNative();
    }

    public static int getDmg() { return sDmg; }
    public static boolean getInv() { return sInv != 0; }
    public static boolean getInfMp() { return sInfMp != 0; }
    public static boolean getInfCd() { return sInfCd != 0; }
    public static int getAtkSpeed() { return sAtkSpeed; }
    public static int getMoveSpeed() { return sMoveSpeed; }
    public static boolean getFullScreen() { return sFullScreen != 0; }
    public static boolean getInfiniteDataPoint() { return sInfiniteDataPoint != 0; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sDmg, sInv, sInfMp, sInfCd, sAtkSpeed, sMoveSpeed, sFullScreen, sInfiniteDataPoint);
        } catch (Throwable ignored) {
        }
    }
}
