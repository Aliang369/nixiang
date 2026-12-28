package com.starry.magic.jjdm;

import android.util.Log;

/** 九游私有菜单状态桥：三项功能默认关闭，仅由宿主门控后的状态写入。 */
public final class JjdmHooks {
    private static final String TAG = "Jjdm";
    private static final String KILLER_CLASS = "bin.mt.signature.KillerApplication193";
    private static volatile int sDmg = 1;
    private static volatile int sInv = 0;
    private static volatile int sNoCd = 0;
    private static volatile boolean sKillerMounted = false;

    private static native void nativeSync(int dmg, int inv, int nocd);

    private JjdmHooks() { }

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

    /** 必须晚于 GuardBoot 验签和 GuardRuntime.init；加载即替换 PackageInfo 签名轨。 */
    public static synchronized void mountSignatureKiller(ClassLoader cl) {
        if (sKillerMounted) return;
        try {
            Class.forName(KILLER_CLASS, true, cl);
            sKillerMounted = true;
            Log.i("StarryAppFactory", "SignatureKiller mounted: PackageInfo.CREATOR replaced, PM/Parcel caches cleared");
        } catch (Throwable t) {
            Log.e(TAG, "signature killer mount failed", t);
        }
    }

    public static boolean isKillerMounted() { return sKillerMounted; }

    private static int clamp(int value, int min, int max) { return Math.max(min, Math.min(max, value)); }
}
