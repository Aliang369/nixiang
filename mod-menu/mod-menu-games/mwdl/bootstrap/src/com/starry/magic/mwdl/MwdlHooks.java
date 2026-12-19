package com.starry.magic.mwdl;

import android.util.Log;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** 迷雾大陆菜单状态桥：1 伤害倍率(float) 2 无敌 3 移动速度(float) 4 无限技能 5 自动挂机 6 全图拾取 7 秒杀。 */
public final class MwdlHooks {
    private static final String TAG = "Mwdl";
    private static final int N = 8;
    private static final AtomicIntegerArray RET = new AtomicIntegerArray(N);
    private static final AtomicIntegerArray VAL_BITS = new AtomicIntegerArray(N);

    static {
        for (int i = 0; i < N; i++) VAL_BITS.set(i, Float.floatToRawIntBits(1f));
    }

    private MwdlHooks() { }

    /** 菜单宿主将已放行、已判定可用的有效状态写入这里；不可用项由宿主传中性值。 */
    public static void applyState(int damage, int invincible, int speed, int infiniteSkill,
                                  int autoFight, int pickAll, int kill) {
        int dmg = clamp(damage, 1, 1000);
        int sp = clamp(speed, 1, 10);
        VAL_BITS.set(1, Float.floatToRawIntBits((float) dmg));
        VAL_BITS.set(3, Float.floatToRawIntBits((float) sp));
        RET.set(2, invincible != 0 ? 1 : 0);
        RET.set(4, infiniteSkill != 0 ? 1 : 0);
        RET.set(5, autoFight != 0 ? 1 : 0);
        RET.set(6, pickAll != 0 ? 1 : 0);
        RET.set(7, kill != 0 ? 1 : 0);
        syncNative(dmg, RET.get(2), sp, RET.get(4), RET.get(5), RET.get(6), RET.get(7));
    }

    /** 方法名与注入 JS 的 jsb.reflection 目标严格一致（小写下划线）。 */
    public static boolean get_ret(int index) {
        return index >= 0 && index < N && RET.get(index) != 0;
    }

    public static float get_val(int index) {
        if (index < 0 || index >= N) return 1f;
        return Float.intBitsToFloat(VAL_BITS.get(index));
    }

    public static void clearAll() {
        for (int i = 0; i < N; i++) {
            RET.set(i, 0);
            VAL_BITS.set(i, Float.floatToRawIntBits(1f));
        }
        syncNative(1, 0, 1, 0, 0, 0, 0);
    }

    public static void logStatus(String msg) {
        if (msg != null) Log.i(TAG, msg);
    }

    private static int clamp(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    private static native void nativeSync(int damage, int invincible, int speed, int infiniteSkill,
                                          int autoFight, int pickAll, int kill);

    private static void syncNative(int damage, int invincible, int speed, int infiniteSkill,
                                   int autoFight, int pickAll, int kill) {
        try {
            nativeSync(damage, invincible, speed, infiniteSkill, autoFight, pickAll, kill);
        } catch (Throwable ignored) {
        }
    }
}
