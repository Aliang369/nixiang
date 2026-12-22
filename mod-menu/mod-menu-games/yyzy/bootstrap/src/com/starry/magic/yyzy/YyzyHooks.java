package com.starry.magic.yyzy;

import android.util.Log;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** 月圆之夜星光版菜单状态桥：native 侧实际值由 nativeSync 写入原子变量。 */
public final class YyzyHooks {
    private static final String TAG = "Yyzy";
    private static final AtomicIntegerArray VALUES = new AtomicIntegerArray(3);

    static {
        VALUES.set(0, 1);
        VALUES.set(1, 0);
        VALUES.set(2, 0);
    }

    private YyzyHooks() { }

    /** 菜单宿主把已放行且可用的有效状态写入这里；不可用项传中性值。 */
    public static void applyState(int damage, int invincible, int infiniteCoins) {
        int dmg = clamp(damage, 1, 100);
        VALUES.set(0, dmg);
        VALUES.set(1, invincible != 0 ? 1 : 0);
        VALUES.set(2, infiniteCoins != 0 ? 1 : 0);
        try {
            nativeSync(dmg, VALUES.get(1), VALUES.get(2));
        } catch (Throwable ignored) {
        }
        Log.i(TAG, "state damage=" + dmg + " invincible=" + VALUES.get(1)
                + " infiniteCoins=" + VALUES.get(2));
    }

    public static int valueOf(int index) {
        return index >= 0 && index < 3 ? VALUES.get(index) : 0;
    }

    public static void clearAll() {
        applyState(1, 0, 0);
    }

    public static void logStatus(String msg) {
        if (msg != null) Log.i(TAG, msg);
    }

    private static int clamp(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    private static native void nativeSync(int damage, int invincible, int infiniteCoins);
}
