package com.starry.magic.ppkdc2;

import android.util.Log;

/** 跑跑卡丁车 定制2 菜单状态桥：native 侧只接收有效档位（百分之一倍率 100..200；氮气延长 0..500 = 0.00–5.00 秒）。 */
public final class Ppkdc2Hooks {
    private static final String TAG = "Ppkdc2";

    private Ppkdc2Hooks() { }

    public static void applyState(int normalHundredths, int nitroHundredths, int extendHundredths) {
        int nm = clamp(normalHundredths, 100, 200);
        int nt = clamp(nitroHundredths, 100, 200);
        int ex = clamp(extendHundredths, 0, 500);
        try {
            nativeSync(nm, nt, ex);
        } catch (Throwable ignored) { }
        Log.i(TAG, "state normal=" + (nm / 100.0) + " nitro=" + (nt / 100.0) + " extend=" + (ex / 100.0) + "s");
    }

    public static void clearAll() {
        applyState(100, 100, 0);
    }

    /** 道具概率配置：ids/weights 一一对应，weight 为 1..100；空数组表示不干预（原版）。 */
    public static void applyItemProbs(int[] ids, int[] weights) {
        try {
            int[] safeIds = ids == null ? new int[0] : ids;
            int[] safeWeights = weights == null ? new int[0] : weights;
            nativeSetItemProbs(safeIds, safeWeights);
        } catch (Throwable ignored) { }
    }

    /** 由菜单宿主在主线程延迟调用：此时 IL2CPP 已初始化，按名解析并装钩。 */
    public static boolean install() {
        try {
            return nativeInit();
        } catch (Throwable t) {
            Log.w(TAG, "nativeInit failed: " + t);
            return false;
        }
    }

    private static int clamp(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    private static native void nativeSync(int normalHundredths, int nitroHundredths, int extendHundredths);
    private static native void nativeSetItemProbs(int[] ids, int[] weights);
    private static native boolean nativeInit();
}
