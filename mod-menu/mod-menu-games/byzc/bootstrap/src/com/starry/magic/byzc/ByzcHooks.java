package com.starry.magic.byzc;

import android.util.Log;

/** 白银之城私有菜单状态桥：5 项功能；伤害/速度默认 1，关闭状态时回中性值。 */
public final class ByzcHooks {
    private static final String TAG = "Byzc";
    private static volatile int sInvincible = 0;
    private static volatile int sDamage = 1;
    private static volatile int sSkill = 0;
    private static volatile int sSpeed = 1;
    private static volatile int sJump = 0;

    private static native void nativeSync(int invincible, int damage, int skill, int speed, int jump);
    private static native String nativeStatus();

    private ByzcHooks() { }

    public static void applyState(int invincible, int damage, int skill, int speed, int jump) {
        sInvincible = bit(invincible);
        sDamage = clamp(damage, 1, 100);
        sSkill = bit(skill);
        sSpeed = clamp(speed, 1, 5);
        sJump = bit(jump);
        try {
            nativeSync(sInvincible, sDamage, sSkill, sSpeed, sJump);
        } catch (Throwable ignored) { }
    }

    public static void clearAll() { applyState(0, 1, 0, 1, 0); }

    private static int bit(int v) { return v != 0 ? 1 : 0; }
    private static int clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

    public static int getInvincible() { return sInvincible; }
    public static int getDamage() { return sDamage; }
    public static int getSkill() { return sSkill; }
    public static int getSpeed() { return sSpeed; }
    public static int getJump() { return sJump; }

    public static String status() {
        try { return nativeStatus(); } catch (Throwable t) { return "native-unavailable"; }
    }

    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }
}
