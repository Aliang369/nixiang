package com.starry.magic.arsbd;

import android.util.Log;

/** 阿瑞斯病毒菜单状态桥：damage 1-100（默认1）；speed 1-3（默认1）；invincible/health/hunger 开关。 */
public final class ArsbdHooks {
    private static final String TAG = "Arsbd";
    private static volatile int sDamage = 1;
    private static volatile int sSpeed = 1;
    private static volatile int sInvincible = 0;
    private static volatile int sInfiniteHealth = 0;
    private static volatile int sNoHunger = 0;
    private static native void nativeSync(int damage, int speed, int invincible, int infiniteHealth, int noHunger);

    private ArsbdHooks() { }

    public static void applyState(int damage, int speed, int invincible, int infiniteHealth, int noHunger) {
        sDamage = Math.max(1, Math.min(100, damage));
        sSpeed = Math.max(1, Math.min(3, speed));
        sInvincible = invincible != 0 ? 1 : 0;
        sInfiniteHealth = infiniteHealth != 0 ? 1 : 0;
        sNoHunger = noHunger != 0 ? 1 : 0;
        syncNative();
    }

    public static void clearAll() {
        sDamage = 1; sSpeed = 1; sInvincible = 0; sInfiniteHealth = 0; sNoHunger = 0;
        syncNative();
    }

    public static int getDamage() { return sDamage; }
    public static int getSpeed() { return sSpeed; }
    public static boolean getInvincible() { return sInvincible != 0; }
    public static boolean getInfiniteHealth() { return sInfiniteHealth != 0; }
    public static boolean getNoHunger() { return sNoHunger != 0; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sDamage, sSpeed, sInvincible, sInfiniteHealth, sNoHunger);
        } catch (Throwable ignored) {
        }
    }
}
