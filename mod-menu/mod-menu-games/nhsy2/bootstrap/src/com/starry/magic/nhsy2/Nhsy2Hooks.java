package com.starry.magic.nhsy2;

import android.util.Log;

/** 霓虹深渊2私有菜单状态桥：只同步本游戏 12 项功能，默认全部关闭。 */
public final class Nhsy2Hooks {
    private static final String TAG = "Nhsy2";
    private static volatile boolean sInstalled;

    private static native void nativeSync(int dmg, int speed, int inv, int full, int jump,
            int std, int bomb, int coin, int crystal, int key, int rainbow);
    private static native void nativeUpgrade();
    private static native void nativeClear();

    private Nhsy2Hooks() { }

    private static int bit(int v) { return v != 0 ? 1 : 0; }
    private static int clamp(int v, int lo, int hi) { return Math.max(lo, Math.min(hi, v)); }

    public static void applyState(int dmg, int speed, int inv, int full, int jump,
            int std, int bomb, int coin, int crystal, int key, int rainbow) {
        sInstalled = true;
        try {
            nativeSync(clamp(dmg, 1, 100), clamp(speed, 1, 10), bit(inv), bit(full), bit(jump),
                    bit(std), bit(bomb), bit(coin), bit(crystal), bit(key), bit(rainbow));
        } catch (Throwable ignored) { }
    }

    /** 武器升级：一次点击只请求升一级。 */
    public static void upgrade() {
        if (!sInstalled) return;
        try { nativeUpgrade(); } catch (Throwable ignored) { }
    }

    public static void clearAll() {
        try { nativeClear(); } catch (Throwable ignored) { }
    }

    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }
}
