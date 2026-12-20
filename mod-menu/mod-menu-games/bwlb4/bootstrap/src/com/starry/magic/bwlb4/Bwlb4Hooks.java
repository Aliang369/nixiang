package com.starry.magic.bwlb4;

import android.util.Log;

/** 保卫萝卜4 菜单状态桥：dmg=百倍伤害倍率(1-100)；inv=萝卜无敌；gold=无限金币；range=全屏攻击。 */
public final class Bwlb4Hooks {
    private static final String TAG = "Bwlb4";
    private static volatile int sDmg = 1;
    private static volatile int sInv = 0;
    private static volatile int sGold = 0;
    private static volatile int sRange = 0;
    private static native void nativeSync(int dmg, int inv, int gold, int range);

    private Bwlb4Hooks() { }

    public static void applyState(int dmg, int inv, int gold, int range) {
        int d = Math.max(1, Math.min(100, dmg));
        sDmg = d;
        sInv = inv != 0 ? 1 : 0;
        sGold = gold != 0 ? 1 : 0;
        sRange = range != 0 ? 1 : 0;
        syncNative();
    }

    public static void clearAll() {
        sDmg = 1; sInv = 0; sGold = 0; sRange = 0;
        syncNative();
    }

    public static int getDmg() { return sDmg; }
    public static boolean getInv() { return sInv != 0; }
    public static boolean getGold() { return sGold != 0; }
    public static boolean getRange() { return sRange != 0; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sDmg, sInv, sGold, sRange);
        } catch (Throwable ignored) {
        }
    }
}