package com.starry.magic.yujian;

import android.util.Log;

/** 遇见菜单状态桥：dmg=百倍伤害倍率(1-100，默认1)；inv=无敌；inf=无限技能；speed=移动速度(1-5，默认1)。 */
public final class YujianHooks {
    private static final String TAG = "Yujian";
    private static volatile int sDmg = 1;
    private static volatile int sInv = 0;
    private static volatile int sInf = 0;
    private static volatile int sSpeed = 1;
    private static native void nativeSync(int dmg, int inv, int inf, int speed);

    private YujianHooks() { }

    public static void applyState(int dmg, int inv, int inf, int speed) {
        int d = Math.max(1, Math.min(100, dmg));
        int sp = Math.max(1, Math.min(5, speed));
        sDmg = d;
        sInv = inv != 0 ? 1 : 0;
        sInf = inf != 0 ? 1 : 0;
        sSpeed = sp;
        syncNative();
    }

    public static void clearAll() {
        sDmg = 1; sInv = 0; sInf = 0; sSpeed = 1;
        syncNative();
    }

    public static int getDmg() { return sDmg; }
    public static boolean getInv() { return sInv != 0; }
    public static boolean getInf() { return sInf != 0; }
    public static int getSpeed() { return sSpeed; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sDmg, sInv, sInf, sSpeed);
        } catch (Throwable ignored) {
        }
    }
}
