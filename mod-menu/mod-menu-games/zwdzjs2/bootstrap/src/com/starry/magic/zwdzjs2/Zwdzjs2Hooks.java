package com.starry.magic.zwdzjs2;

import android.util.Log;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** 植物大战僵尸2 菜单状态桥：索引 0=无限阳光 1=放置无CD。 */
public final class Zwdzjs2Hooks {
    private static final String TAG = "Zwdzjs2";
    private static final int N = 2;
    private static final AtomicIntegerArray RET = new AtomicIntegerArray(N);
    private static native void nativeSync(int sun, int cd);

    private Zwdzjs2Hooks() { }

    public static void applyState(int sun, int cd) {
        RET.set(0, sun != 0 ? 1 : 0);
        RET.set(1, cd != 0 ? 1 : 0);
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
            nativeSync(RET.get(0), RET.get(1));
        } catch (Throwable ignored) {
        }
    }
}
