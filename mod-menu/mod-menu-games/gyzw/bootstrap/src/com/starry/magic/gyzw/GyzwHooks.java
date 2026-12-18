package com.starry.magic.gyzw;

import android.util.Log;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** 光阴之外菜单状态桥：索引 0=百倍伤害 1=超级无敌 2=战斗加速 3=免广告。 */
public final class GyzwHooks {
    private static final String TAG = "Gyzw";
    private static final int N = 4;
    private static final AtomicIntegerArray RET = new AtomicIntegerArray(N);
    private static final AtomicIntegerArray VAL = new AtomicIntegerArray(N);
    private static native void nativeSync(int dmg, int inv, int speed, int noad);

    static {
        VAL.set(2, 1);
    }

    private GyzwHooks() { }

    public static void applyState(int dmg, int inv, int speed, int noad) {
        int sp = speed < 1 ? 1 : (speed > 10 ? 10 : speed);
        RET.set(0, dmg != 0 ? 1 : 0);
        RET.set(1, inv != 0 ? 1 : 0);
        RET.set(2, sp > 1 ? 1 : 0);
        RET.set(3, noad != 0 ? 1 : 0);
        VAL.set(2, sp);
        syncNative();
    }

    public static void setRet(int index, boolean on) {
        if (index >= 0 && index < N) RET.set(index, on ? 1 : 0);
        syncNative();
    }

    public static boolean getRet(int index) {
        return index >= 0 && index < N && RET.get(index) != 0;
    }

    public static void setVal(int index, int v) {
        if (index == 2) {
            int sp = v < 1 ? 1 : (v > 10 ? 10 : v);
            VAL.set(2, sp);
            RET.set(2, sp > 1 ? 1 : 0);
        }
        syncNative();
    }

    public static int getVal(int index) {
        if (index == 2) {
            int v = VAL.get(2);
            return v > 0 ? v : 1;
        }
        return 1;
    }

    public static void setNoAd(boolean on) {
        RET.set(3, on ? 1 : 0);
        syncNative();
    }

    public static boolean shouldSkipAd() {
        return RET.get(3) != 0;
    }

    public static void clearAll() {
        for (int i = 0; i < N; i++) RET.set(i, 0);
        VAL.set(2, 1);
        syncNative();
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(RET.get(0), RET.get(1), getVal(2), RET.get(3));
        } catch (Throwable ignored) {
        }
    }
}
