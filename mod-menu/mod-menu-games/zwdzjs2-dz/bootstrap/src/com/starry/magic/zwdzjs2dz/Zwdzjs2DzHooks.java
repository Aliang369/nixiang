package com.starry.magic.zwdzjs2dz;

import android.util.Log;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** 植物大战僵尸2（定制）菜单状态桥：0=无限阳光 1=放置无CD 2=自动拾取 3=植物无敌 4=重叠种植 5=战斗加速。 */
public final class Zwdzjs2DzHooks {
    private static final String TAG = "Zwdzjs2Dz";
    private static final int N = 6;
    private static final AtomicIntegerArray RET = new AtomicIntegerArray(N);
    private static native void nativeSync(int sun, int cd, int autoCollect, int invincible, int overlap, int speed);

    private Zwdzjs2DzHooks() { }

    public static void applyState(int sun, int cd, int autoCollect, int invincible, int overlap, int speed) {
        RET.set(0, sun != 0 ? 1 : 0);
        RET.set(1, cd != 0 ? 1 : 0);
        RET.set(2, autoCollect != 0 ? 1 : 0);
        RET.set(3, invincible != 0 ? 1 : 0);
        RET.set(4, overlap != 0 ? 1 : 0);
        RET.set(5, speed < 0 ? 0 : (speed > 10 ? 10 : speed));
        syncNative();
    }

    public static void clearAll() {
        for (int i = 0; i < N; i++) RET.set(i, 0);
        syncNative();
    }

    public static boolean getRet(int index) {
        return index >= 0 && index < N && RET.get(index) != 0;
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(RET.get(0), RET.get(1), RET.get(2), RET.get(3), RET.get(4), RET.get(5));
        } catch (Throwable ignored) {
        }
    }
}
