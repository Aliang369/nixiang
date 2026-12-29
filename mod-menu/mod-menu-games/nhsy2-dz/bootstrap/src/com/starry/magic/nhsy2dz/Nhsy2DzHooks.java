package com.starry.magic.nhsy2dz;

import android.util.Log;

/** 霓虹深渊2（定制）私有菜单状态桥：只同步本游戏 4 项功能（无敌/无限跳/武器升级/解锁全部角色），默认全部关闭。 */
public final class Nhsy2DzHooks {
    private static final String TAG = "Nhsy2Dz";
    private static volatile boolean sInstalled;

    private static native void nativeSync(int inv, int jump, int charUnlock);
    private static native void nativeUpgrade();
    private static native void nativeClear();

    private Nhsy2DzHooks() { }

    private static int bit(int v) { return v != 0 ? 1 : 0; }

    public static void applyState(int inv, int jump, int charUnlock) {
        sInstalled = true;
        try {
            nativeSync(bit(inv), bit(jump), bit(charUnlock));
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
