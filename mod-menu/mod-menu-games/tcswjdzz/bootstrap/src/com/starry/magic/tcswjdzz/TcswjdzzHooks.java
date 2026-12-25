package com.starry.magic.tcswjdzz;

import android.util.Log;

import java.util.concurrent.atomic.AtomicInteger;

/** 贪吃蛇无尽大作战菜单状态桥：伤害倍率 1..1000、无敌 0/1、免广告 0/1、全局加速 1..20。 */
public final class TcswjdzzHooks {
    private static final String TAG = "Tcswjdzz";
    private static final AtomicInteger DAMAGE = new AtomicInteger(1);
    private static final AtomicInteger INVINCIBLE = new AtomicInteger(0);
    private static final AtomicInteger NO_AD = new AtomicInteger(0);
    private static final AtomicInteger SPEED = new AtomicInteger(1);
    private static native void nativeSync(int damage, int inv, int noAd, int speed);

    private TcswjdzzHooks() { }

    public static void applyState(int damage, int inv, int noAd, int speed) {
        int d = damage < 1 ? 1 : (damage > 1000 ? 1000 : damage);
        int sp = speed < 1 ? 1 : (speed > 20 ? 20 : speed);
        DAMAGE.set(d);
        INVINCIBLE.set(inv != 0 ? 1 : 0);
        NO_AD.set(noAd != 0 ? 1 : 0);
        SPEED.set(sp);
        Log.i(TAG, "state damage=" + d + " inv=" + (inv != 0 ? 1 : 0)
                + " noAd=" + (noAd != 0 ? 1 : 0) + " speed=" + sp);
        syncNative();
    }

    public static int getDamage() { return DAMAGE.get(); }
    public static boolean isInvincible() { return INVINCIBLE.get() != 0; }
    public static boolean shouldSkipAd() { return NO_AD.get() != 0; }
    public static int getSpeed() { return SPEED.get(); }

    public static void clearAll() {
        DAMAGE.set(1);
        INVINCIBLE.set(0);
        NO_AD.set(0);
        SPEED.set(1);
        syncNative();
    }

    private static void syncNative() {
        try {
            nativeSync(DAMAGE.get(), INVINCIBLE.get(), NO_AD.get(), SPEED.get());
        } catch (Throwable ignored) {
        }
    }
}