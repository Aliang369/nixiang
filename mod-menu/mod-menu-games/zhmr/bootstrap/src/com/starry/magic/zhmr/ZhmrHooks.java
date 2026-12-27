package com.starry.magic.zhmr;

import android.util.Log;

/**
 * 战魂铭人私有菜单状态桥（game_id=zhmr，8 项功能）。
 *
 * 位号必须与 native ZhmrMod.h 的 ZhmrFeat 及 host StarlightCatalog 顺序一致：
 *   1 无敌 / 2 秒杀 / 3 无限技能 / 4 局内无限金币 /
 *   5 无限货币 / 6 无限道具 / 7 解锁全角色与技能 / 8 解锁全皮肤
 *
 * 一次性把 8 位打成 bitmask 下发（nativeSync(int)），native 侧每 200ms 展开成 bool 数组。
 */
public final class ZhmrHooks {
    private static final String TAG = "Zhmr";
    private static volatile boolean sInstalled;

    private static native void nativeSync(int bits);
    private static native void nativeClear();

    private ZhmrHooks() { }

    private static int bit(boolean v) { return v ? 1 : 0; }

    /** 8 项开关一次性下发。任意异常都不抛出，避免影响菜单交互。 */
    public static void applyState(boolean god, boolean onehit, boolean skill, boolean coin,
            boolean currency, boolean items, boolean unlock, boolean skin) {
        sInstalled = true;
        int bits = (bit(god) << 1) | (bit(onehit) << 2) | (bit(skill) << 3) | (bit(coin) << 4)
                | (bit(currency) << 5) | (bit(items) << 6) | (bit(unlock) << 7) | (bit(skin) << 8);
        try {
            nativeSync(bits);
        } catch (Throwable ignored) { }
    }

    /** 退出菜单 / 授权失效：全部复位。 */
    public static void clearAll() {
        try {
            nativeClear();
        } catch (Throwable ignored) { }
    }

    public static boolean installed() { return sInstalled; }

    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }
}
