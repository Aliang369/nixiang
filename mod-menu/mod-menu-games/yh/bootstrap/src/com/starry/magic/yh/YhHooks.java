package com.starry.magic.yh;

import android.util.Log;

/** 异环私有菜单状态桥：只同步本游戏 6 项功能，默认全部关闭。 */
public final class YhHooks {
    private static final String TAG = "Yh";
    private static volatile int sInv = 0;
    private static volatile int sDmg = 1;
    private static volatile int sJump = 0;
    private static volatile int sMove = 1;
    private static volatile int sSkill = 0;
    private static volatile int sRange = 0;

    private static native void nativeSync(int inv, int dmg, int jump, int move, int skill, int range);

    private YhHooks() { }

    public static void applyState(int inv, int dmg, int jump, int move, int skill, int range) {
        sInv = bit(inv);
        sDmg = Math.max(1, Math.min(100, dmg));
        sJump = bit(jump);
        sMove = Math.max(1, Math.min(5, move));
        sSkill = bit(skill);
        sRange = bit(range);
        syncNative();
    }

    public static void clearAll() {
        applyState(0, 1, 0, 1, 0, 0);
    }

    private static int bit(int v) { return v != 0 ? 1 : 0; }

    public static boolean getInv() { return sInv != 0; }
    public static int getDmg() { return sDmg; }
    public static boolean getJump() { return sJump != 0; }
    public static int getMove() { return sMove; }
    public static boolean getSkill() { return sSkill != 0; }
    public static boolean getRange() { return sRange != 0; }

    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }

    private static void syncNative() {
        try {
            nativeSync(sInv, sDmg, sJump, sMove, sSkill, sRange);
        } catch (Throwable ignored) { }
    }
}
