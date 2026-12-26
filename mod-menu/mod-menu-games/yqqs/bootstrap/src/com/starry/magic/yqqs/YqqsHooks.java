package com.starry.magic.yqqs;

import android.util.Log;

/** 六项菜单状态桥：res=无限资源；dmg=伤害倍率1-100；inv=无敌；skill=无限技能；mspeed=移速1-3；fspeed=射速1-10。 */
public final class YqqsHooks {
    private static final String TAG = "Yqqs";
    private static volatile int sRes = 0;
    private static volatile int sDmg = 1;
    private static volatile int sInv = 0;
    private static volatile int sSkill = 0;
    private static volatile int sMspeed = 1;
    private static volatile int sFspeed = 1;
    private static native void nativeSync(int res, int dmg, int inv, int skill, int mspeed, int fspeed);
    private static native int nativeUnavailableMask();

    private YqqsHooks() { }

    public static void applyState(int res, int dmg, int inv, int skill, int mspeed, int fspeed) {
        sRes = res != 0 ? 1 : 0;
        sDmg = Math.max(1, Math.min(100, dmg));
        sInv = inv != 0 ? 1 : 0;
        sSkill = skill != 0 ? 1 : 0;
        sMspeed = Math.max(1, Math.min(3, mspeed));
        sFspeed = Math.max(1, Math.min(10, fspeed));
        syncNative();
    }

    public static void clearAll() {
        sRes = 0; sDmg = 1; sInv = 0; sSkill = 0; sMspeed = 1; sFspeed = 1;
        syncNative();
    }

    /** 返回 native 是否判定该功能在当前版本不可用（锚点缺失）。未知 id 视为可用。 */
    public static boolean isAvailable(String itemId) {
        int bit = bitOf(itemId);
        if (bit < 0) return true;
        try {
            return (nativeUnavailableMask() & (1 << bit)) == 0;
        } catch (Throwable t) {
            return true;
        }
    }

    private static int bitOf(String id) {
        if (id == null) return -1;
        if ("resource.infinite".equals(id)) return 0;
        if ("combat.damageMultiplier".equals(id)) return 1;
        if ("combat.invincible".equals(id)) return 2;
        if ("skill.infinite".equals(id)) return 3;
        if ("movement.speedMultiplier".equals(id)) return 4;
        if ("combat.fireRateMultiplier".equals(id)) return 5;
        return -1;
    }

    private static void syncNative() {
        try {
            nativeSync(sRes, sDmg, sInv, sSkill, sMspeed, sFspeed);
        } catch (Throwable t) {
            Log.w(TAG, "nativeSync failed: " + t);
        }
    }
}
