package com.starry.magic.sc33;

import android.util.Log;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** 生存33天菜单状态桥：1=百倍伤害 2=无敌 3=全屏秒杀 4=免广告 5=攻速 6=战斗加速。 */
public final class Sc33Hooks {
    private static final String TAG = "Sc33";
    private static final int N = 8;
    private static final AtomicIntegerArray RET = new AtomicIntegerArray(N);
    private static final AtomicIntegerArray VAL = new AtomicIntegerArray(N);
    private static native void nativeSync(int dmg, int inv, int aoe, int atk, int noad, int speed);

    static {
        VAL.set(5, 1);
        VAL.set(6, 1);
    }

    private Sc33Hooks() { }

    /** 由私有菜单宿主调用；六个值全部经过宿主放行/账号门控后才会传到这里。 */
    public static void applyState(int dmg, int inv, int aoe, int atk, int noad, int speed) {
        int atkMul = atk < 1 ? 1 : (atk > 10 ? 10 : atk);
        int sp = speed < 1 ? 1 : (speed > 5 ? 5 : speed);
        RET.set(1, dmg != 0 ? 1 : 0);
        RET.set(2, inv != 0 ? 1 : 0);
        RET.set(3, aoe != 0 ? 1 : 0);
        RET.set(4, noad != 0 ? 1 : 0);
        RET.set(5, atkMul > 1 ? 1 : 0);
        RET.set(6, sp > 1 ? 1 : 0);
        VAL.set(5, atkMul);
        VAL.set(6, sp);
        syncNative();
    }

    public static boolean getRet(int index) {
        return index >= 0 && index < N && RET.get(index) != 0;
    }

    public static int getAtkMul() {
        int v = VAL.get(5);
        return v > 0 ? v : 1;
    }

    public static int getBattleSpeed() {
        int v = VAL.get(6);
        return v > 0 ? v : 1;
    }

    public static boolean shouldSkipAd() {
        return RET.get(4) != 0;
    }

    public static void clearAll() {
        for (int i = 0; i < N; i++) RET.set(i, 0);
        VAL.set(5, 1);
        VAL.set(6, 1);
        syncNative();
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void syncNative() {
        try {
            nativeSync(RET.get(1), RET.get(2), RET.get(3), getAtkMul(), RET.get(4), getBattleSpeed());
        } catch (Throwable ignored) {
        }
    }
}
