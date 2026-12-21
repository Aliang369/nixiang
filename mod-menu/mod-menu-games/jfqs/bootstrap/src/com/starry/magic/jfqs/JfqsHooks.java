package com.starry.magic.jfqs;

import android.util.Log;

/** 疾风骑士私有菜单状态桥：只同步本游戏 15 项功能，默认全部关闭。 */
public final class JfqsHooks {
    private static final String TAG = "Jfqs";
    private static volatile int sDmg = 1;
    private static volatile int sMove = 1;
    private static volatile int sInv = 0;
    private static volatile int sMoney = 0;
    private static volatile int sSkill = 0;
    private static volatile int sJump = 0;
    private static volatile int sNoAd = 0;
    private static volatile int sChar = 0;
    private static volatile int sSkin = 0;
    private static volatile int sWeapon = 0;
    private static volatile int sPet = 0;
    private static volatile int sArtifact = 0;
    private static volatile int sUnlockSkill = 0;
    private static volatile int sSynergy = 0;
    private static volatile int sEnhance = 0;

    private static native void nativeSync(int dmg, int move, int inv, int money, int skill, int jump,
            int noAd, int chr, int skin, int weapon, int pet, int artifact, int unlockSkill,
            int synergy, int enhance);

    private JfqsHooks() { }

    public static void applyState(int dmg, int move, int inv, int money, int skill, int jump,
            int noAd, int chr, int skin, int weapon, int pet, int artifact, int unlockSkill,
            int synergy, int enhance) {
        sDmg = Math.max(1, Math.min(100, dmg));
        sMove = Math.max(1, Math.min(20, move));
        sInv = bit(inv); sMoney = bit(money); sSkill = bit(skill); sJump = bit(jump);
        sNoAd = bit(noAd); sChar = bit(chr); sSkin = bit(skin); sWeapon = bit(weapon);
        sPet = bit(pet); sArtifact = bit(artifact); sUnlockSkill = bit(unlockSkill);
        sSynergy = bit(synergy); sEnhance = bit(enhance);
        syncNative();
    }

    public static void clearAll() {
        applyState(1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    }

    private static int bit(int v) { return v != 0 ? 1 : 0; }

    public static int getDmg() { return sDmg; }
    public static int getMove() { return sMove; }
    public static boolean getInv() { return sInv != 0; }
    public static boolean getMoney() { return sMoney != 0; }
    public static boolean getSkill() { return sSkill != 0; }
    public static boolean getJump() { return sJump != 0; }
    public static boolean getNoAd() { return sNoAd != 0; }
    public static boolean getChar() { return sChar != 0; }
    public static boolean getSkin() { return sSkin != 0; }
    public static boolean getWeapon() { return sWeapon != 0; }
    public static boolean getPet() { return sPet != 0; }
    public static boolean getArtifact() { return sArtifact != 0; }
    public static boolean getUnlockSkill() { return sUnlockSkill != 0; }
    public static boolean getSynergy() { return sSynergy != 0; }
    public static boolean getEnhance() { return sEnhance != 0; }

    public static void logStatus(String msg) { Log.i(TAG, msg == null ? "" : msg); }

    private static void syncNative() {
        try {
            nativeSync(sDmg, sMove, sInv, sMoney, sSkill, sJump, sNoAd, sChar, sSkin,
                    sWeapon, sPet, sArtifact, sUnlockSkill, sSynergy, sEnhance);
        } catch (Throwable ignored) { }
    }
}
