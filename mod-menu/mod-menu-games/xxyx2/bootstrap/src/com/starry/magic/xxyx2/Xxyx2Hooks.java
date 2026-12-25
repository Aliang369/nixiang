package com.starry.magic.xxyx2;

import android.util.Log;

/** 消消英雄2 菜单状态桥：伤害 1-10（默认1）、无敌开关（默认关）、解锁自动战斗（默认关）。 */
public final class Xxyx2Hooks {
    private static final String TAG = "Xxyx2";
    private static volatile int sDamage = 1;
    private static volatile int sInvincible = 0;
    private static volatile int sUnlock = 0;
    private static native void nativeSync(int damage, int invincible, int unlock);
    private static native void nativeGameReady();

    private Xxyx2Hooks() { }

    public static void applyState(int damage, int invincible, int unlock) {
        sDamage = Math.max(1, Math.min(10, damage));
        sInvincible = invincible != 0 ? 1 : 0;
        sUnlock = unlock != 0 ? 1 : 0;
        syncNative();
    }

    public static void clearAll() {
        sDamage = 1; sInvincible = 0; sUnlock = 0;
        syncNative();
    }

    /** 只有官方 PuzzleActivity 已恢复后才通知 native 触碰 IL2CPP。 */
    public static void notifyGameReady() {
        try {
            nativeGameReady();
        } catch (Throwable ignored) {
        }
    }

    public static int getDamage() { return sDamage; }
    public static boolean getInvincible() { return sInvincible != 0; }
    public static boolean getUnlock() { return sUnlock != 0; }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(sDamage, sInvincible, sUnlock);
        } catch (Throwable ignored) {
        }
    }
}
