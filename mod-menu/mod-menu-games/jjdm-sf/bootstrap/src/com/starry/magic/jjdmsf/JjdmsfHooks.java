package com.starry.magic.jjdmsf;

import android.util.Log;

/** 私服私有菜单状态桥：三项功能默认关闭，仅由宿主门控后的状态写入。 */
public final class JjdmsfHooks {
    private static final String TAG = "Jjdmsf";
    private static volatile int sDmg = 1;
    private static volatile int sInv = 0;
    private static volatile int sNoCd = 0;

    private static native void nativeSync(int dmg, int inv, int nocd);

    private JjdmsfHooks() { }

    public static void applyState(int dmg, int inv, int nocd) {
        sDmg = clamp(dmg, 1, 100);
        sInv = inv != 0 ? 1 : 0;
        sNoCd = nocd != 0 ? 1 : 0;
        try {
            nativeSync(sDmg, sInv, sNoCd);
        } catch (Throwable ignored) { }
    }

    public static void clearAll() {
        applyState(1, 0, 0);
    }

    private static int clamp(int value, int min, int max) { return Math.max(min, Math.min(max, value)); }
}
