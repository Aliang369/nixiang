package com.starry.magic.yimo;

import android.util.Log;

/** 伊莫私有菜单状态桥：六项功能全部默认关闭，仅由宿主门控后的状态写入。 */
public final class YimoHooks {
    private static final String TAG = "Yimo";
    private static volatile int sExecute = 0;
    private static volatile int sSpeed = 1;
    private static volatile int sInv = 0;
    private static volatile int sJump = 0;
    private static volatile int sStamina = 0;
    private static volatile int sTeleport = 0;

    private static native void nativeSync(int execute, int speed, int inv, int jump, int stamina, int teleport);

    private YimoHooks() { }

    public static void applyState(int execute, int speed, int inv, int jump, int stamina, int teleport) {
        sExecute = bit(execute);
        sSpeed = clamp(speed, 1, 10);
        sInv = bit(inv);
        sJump = bit(jump);
        sStamina = bit(stamina);
        sTeleport = bit(teleport);
        try {
            nativeSync(sExecute, sSpeed, sInv, sJump, sStamina, sTeleport);
        } catch (Throwable ignored) { }
    }

    public static void clearAll() {
        applyState(0, 1, 0, 0, 0, 0);
    }

    public static void logStatus(String message) {
        Log.i(TAG, message == null ? "" : message);
    }

    private static int bit(int value) { return value != 0 ? 1 : 0; }
    private static int clamp(int value, int min, int max) { return Math.max(min, Math.min(max, value)); }
}
