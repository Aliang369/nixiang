package com.starry.magic.zjmc;

import android.util.Log;

/** 追迹迷城私有菜单状态桥：五项开关默认关闭，仅由宿主门控后的状态写入。 */
public final class ZjmcHooks {
    private static final String TAG = "Zjmc";
    private static volatile int sSeckill = 0;
    private static volatile int sInvincible = 0;
    private static volatile int sAoe = 0;
    private static volatile int sInfiniteSkill = 0;
    private static volatile int sNoAd = 0;
    private static native void nativeSync(int seckill, int invincible, int aoe, int infiniteSkill, int noAd);
    private static native void nativeGameReady();

    private ZjmcHooks() { }

    public static void applyState(int seckill, int invincible, int aoe, int infiniteSkill, int noAd) {
        sSeckill = seckill != 0 ? 1 : 0;
        sInvincible = invincible != 0 ? 1 : 0;
        sAoe = aoe != 0 ? 1 : 0;
        sInfiniteSkill = infiniteSkill != 0 ? 1 : 0;
        sNoAd = noAd != 0 ? 1 : 0;
        try {
            nativeSync(sSeckill, sInvincible, sAoe, sInfiniteSkill, sNoAd);
        } catch (Throwable t) {
            Log.w(TAG, "nativeSync failed: " + t);
        }
    }

    public static void clearAll() {
        applyState(0, 0, 0, 0, 0);
    }

    /** 只有官方 UnityPlayerActivity 已恢复后才通知 native 触碰 IL2CPP。 */
    public static void notifyGameReady() {
        try {
            nativeGameReady();
        } catch (Throwable ignored) {
        }
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }
}
