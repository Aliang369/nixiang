package com.starry.magic.dfgyl;

import android.util.Log;

/** 东方归言录菜单状态桥：伤害 1-100（默认1）、加速 1-3（默认1）、无敌开关（默认关）。 */
public final class DfgylHooks {
    private static final String TAG = "Dfgyl";
    private static volatile int sDamage = 1;
    private static volatile int sSpeed = 1;
    private static volatile int sInvincible = 0;
    private static native void nativeSync(int damage, int speed, int invincible);

    private DfgylHooks() { }

    public static void applyState(int damage, int speed, int invincible) {
        sDamage = Math.max(1, Math.min(100, damage));
        sSpeed = Math.max(1, Math.min(3, speed));
        sInvincible = invincible != 0 ? 1 : 0;
        syncNative();
    }

    public static void clearAll() {
        sDamage = 1; sSpeed = 1; sInvincible = 0;
        syncNative();
    }

    public static int getDamage() { return sDamage; }
    public static int getSpeed() { return sSpeed; }
    public static boolean getInvincible() { return sInvincible != 0; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sDamage, sSpeed, sInvincible);
        } catch (Throwable ignored) {
        }
    }
}