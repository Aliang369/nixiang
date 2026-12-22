package com.starry.magic.sycs1;

import android.util.Log;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** 圣翼传说 定制1 菜单状态桥：native 侧实际值由 nativeSync 写入原子变量。 */
public final class Sycs1Hooks {
    private static final String TAG = "Sycs1";
    private static final AtomicIntegerArray VALUES = new AtomicIntegerArray(10);
    private static volatile boolean sMapTeleportOn;

    static {
        VALUES.set(0, 1);       // 伤害倍率默认 1（关）
        VALUES.set(6, -1);      // 转盘自选奖励下标，-1 = 不干预
    }

    private Sycs1Hooks() { }

    /**
     * 菜单宿主将已放行、已判定可用的有效状态写入这里；不可用项由宿主传中性值。
     * damage 1..1000；invincible/aoe/gemAlways/socket3/mapTeleport 0|1；rouletteSel -1 或 奖励编码。
     */
    public static void applyState(int damage, int invincible, int aoe, int gemAlways,
                                  int socket3, int mapTeleport, int rouletteSel,
                                  int fishAuto, int fishRare) {
        int dmg = clamp(damage, 1, 1000);
        VALUES.set(0, dmg);
        VALUES.set(1, invincible != 0 ? 1 : 0);
        VALUES.set(2, aoe != 0 ? 1 : 0);
        VALUES.set(3, gemAlways != 0 ? 1 : 0);
        VALUES.set(4, socket3 != 0 ? 1 : 0);
        VALUES.set(5, mapTeleport != 0 ? 1 : 0);
        VALUES.set(6, rouletteSel);
        VALUES.set(7, fishAuto != 0 ? 1 : 0);
        VALUES.set(8, fishRare != 0 ? 1 : 0);
        sMapTeleportOn = mapTeleport != 0;
        try {
            nativeSync(dmg, VALUES.get(1), VALUES.get(2), VALUES.get(3), VALUES.get(4),
                    VALUES.get(5), rouletteSel, VALUES.get(7), VALUES.get(8));
        } catch (Throwable ignored) {
        }
        Log.i(TAG, "state dmg=" + dmg + " inv=" + VALUES.get(1) + " aoe=" + VALUES.get(2)
                + " gem=" + VALUES.get(3) + " sock3=" + VALUES.get(4) + " map=" + VALUES.get(5)
                + " roulette=" + rouletteSel + " fishAuto=" + VALUES.get(7)
                + " fishRare=" + VALUES.get(8));
    }

    /** 创意工坊地图列表用：地图传送总开关（游戏功能里的「地图传送」）当前是否有效开启。 */
    public static boolean isMapTeleportOn() {
        return sMapTeleportOn;
    }

    public static int valueOf(int index) {
        return index >= 0 && index < 10 ? VALUES.get(index) : 0;
    }

    /** 由创意工坊地图列表调用：传送到指定场景 build index（native 侧再次校验地图传送开关）。 */
    public static void teleport(int sceneIndex) {
        try {
            nativeTeleport(sceneIndex);
        } catch (Throwable t) {
            Log.w(TAG, "teleport failed: " + t);
        }
    }

    public static void clearAll() {
        applyState(1, 0, 0, 0, 0, 0, -1, 0, 0);
    }

    public static void logStatus(String msg) {
        if (msg != null) Log.i(TAG, msg);
    }

    private static int clamp(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    private static native void nativeSync(int damage, int invincible, int aoe, int gemAlways,
                                          int socket3, int mapTeleport, int rouletteSel,
                                          int fishAuto, int fishRare);
    private static native void nativeTeleport(int sceneIndex);
}
