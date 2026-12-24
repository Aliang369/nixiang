package com.starry.magic.yszx;

import android.util.Log;
import java.util.concurrent.atomic.AtomicIntegerArray;

/** 勇士之心菜单状态桥：索引沿用旧菜单槽位 1..12（0/9 为占位）。 */
public final class YszxHooks {
    private static final String TAG = "Yszx";
    private static final int N = 13;
    private static final AtomicIntegerArray RET = new AtomicIntegerArray(N);
    private static final AtomicIntegerArray VAL = new AtomicIntegerArray(N);
    private static native void nativeSync(int damage, int kill, int inv, int skill, int move, int bspeed, int auto, int gold, int repeat, int sell, int deco);
    static { VAL.set(1, 1); VAL.set(5, 1); VAL.set(6, 1); }
    private YszxHooks() { }
    private static int clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
    public static void applyState(int damage, int kill, int inv, int skill, int move, int bspeed, int auto, int gold, int repeat, int sell, int deco) {
        int dmg = clamp(damage, 1, 50);
        int mv = clamp(move, 1, 10);
        int bs = clamp(bspeed, 1, 5);
        RET.set(1, dmg > 1 ? 1 : 0); VAL.set(1, dmg);
        RET.set(2, kill != 0 ? 1 : 0);
        RET.set(3, inv != 0 ? 1 : 0);
        RET.set(4, skill != 0 ? 1 : 0);
        RET.set(5, mv > 1 ? 1 : 0); VAL.set(5, mv);
        RET.set(6, bs > 1 ? 1 : 0); VAL.set(6, bs);
        RET.set(7, auto != 0 ? 1 : 0);
        RET.set(8, gold != 0 ? 1 : 0);
        RET.set(10, repeat != 0 ? 1 : 0);
        RET.set(11, sell != 0 ? 1 : 0);
        RET.set(12, deco != 0 ? 1 : 0);
        syncNative();
    }
    public static boolean getRet(int index) { return index >= 0 && index < N && RET.get(index) != 0; }
    public static int getVal(int index) {
        if (index == 1) return Math.max(1, VAL.get(1));
        if (index == 5) return Math.max(1, VAL.get(5));
        if (index == 6) return Math.max(1, VAL.get(6));
        return 1;
    }
    public static void clearAll() {
        for (int i = 0; i < N; i++) RET.set(i, 0);
        VAL.set(1, 1); VAL.set(5, 1); VAL.set(6, 1);
        syncNative();
    }
    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }
    private static void syncNative() {
        try { nativeSync(getVal(1), RET.get(2), RET.get(3), RET.get(4), getVal(5), getVal(6), RET.get(7), RET.get(8), RET.get(10), RET.get(11), RET.get(12)); } catch (Throwable ignored) { }
    }
}
