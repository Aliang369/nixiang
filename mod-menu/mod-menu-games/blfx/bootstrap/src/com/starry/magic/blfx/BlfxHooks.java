package com.starry.magic.blfx;

import android.util.Log;

/** 爆裂防线菜单状态桥：dmg=伤害倍率(1-100,1=关)，inv=无敌，speed=战斗加速(1-10,1=关)。 */
public final class BlfxHooks {
    private static final String TAG = "Blfx";
    private static volatile int sDmg = 1;
    private static volatile int sInv = 0;
    private static volatile int sSpeed = 1;

    private static native void nativeSync(int dmg, int inv, int speed);

    private BlfxHooks() { }

    public static void applyState(int dmg, int inv, int speed) {
        sDmg = Math.max(1, Math.min(100, dmg));
        sInv = inv != 0 ? 1 : 0;
        sSpeed = Math.max(1, Math.min(10, speed));
        syncNative();
    }

    /** 菜单宿主关闭时回到中性状态：伤害倍率/加速=1，无敌=关。 */
    public static void clearAll() {
        sDmg = 1; sInv = 0; sSpeed = 1;
        syncNative();
    }

    public static int getDmg() { return sDmg; }
    public static boolean getInv() { return sInv != 0; }
    public static int getSpeed() { return sSpeed; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sDmg, sInv, sSpeed);
        } catch (Throwable ignored) {
        }
    }
}
