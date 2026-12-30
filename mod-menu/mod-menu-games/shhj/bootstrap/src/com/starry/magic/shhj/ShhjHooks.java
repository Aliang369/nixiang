package com.starry.magic.shhj;

import android.util.Log;

/** 山海幻境菜单状态桥：get_ret(2)=无敌，get_ret(3)=百倍伤害，get_ret(4)=五倍伤害（BOSS）。 */
public final class ShhjHooks {
    private static final String TAG = "Shhj";
    private static volatile boolean sInv;
    private static volatile boolean sDmg100;
    private static volatile boolean sDmg5;
    private static native void nativeSync(int inv, int dmg100, int dmg5);

    private ShhjHooks() { }

    public static void applyState(int inv, int dmg100, int dmg5) {
        sInv = inv != 0;
        sDmg100 = dmg100 != 0;
        sDmg5 = dmg5 != 0;
        try {
            nativeSync(sInv ? 1 : 0, sDmg100 ? 1 : 0, sDmg5 ? 1 : 0);
        } catch (Throwable ignored) {
        }
    }

    public static boolean getRet(int index) {
        if (index == 2) return sInv;
        if (index == 3) return sDmg100;
        if (index == 4) return sDmg5;
        return false;
    }

    public static void clearAll() {
        applyState(0, 0, 0);
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }
}
