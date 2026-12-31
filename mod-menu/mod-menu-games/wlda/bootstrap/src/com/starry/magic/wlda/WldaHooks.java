package com.starry.magic.wlda;

import android.util.Log;

/** 五项功能槽桥：槽1 玩家无敌(0/1)、槽2 百倍伤害(0..100)、槽3 无限技能(0/1)、槽4 百倍攻速(0..100)、槽5 移动倍率(0..5)。 */
public final class WldaHooks {
    private static final String TAG = "Wlda";
    private static native void nativeSync(int slot1, int slot2, int slot3, int slot4, int slot5);

    private WldaHooks() { }

    public static void applyState(int slot1, int slot2, int slot3, int slot4, int slot5) {
        int s1 = clamp(slot1, 0, 1);
        int s2 = clamp(slot2, 0, 100);
        int s3 = clamp(slot3, 0, 1);
        int s4 = clamp(slot4, 0, 100);
        int s5 = clamp(slot5, 0, 5);
        try {
            nativeSync(s1, s2, s3, s4, s5);
        } catch (Throwable ignored) {
        }
    }

    public static void clearAll() {
        applyState(0, 0, 0, 0, 0);
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static int clamp(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }
}
