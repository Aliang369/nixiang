package com.starry.magic.lmskzs;

/** 绿梦私有菜单状态桥：五项功能默认关闭，仅由宿主门控后的状态写入。 */
public final class LmskzsHooks {
    private static native void nativeSync(int hp, int speed, int dmg, int skill, int jump);

    private LmskzsHooks() { }

    public static void applyState(int hp, int speed, int dmg, int skill, int jump) {
        if (hp < 0) hp = 0;
        if (hp > 999999999) hp = 999999999;
        if (speed < 1) speed = 1;
        if (speed > 10) speed = 10;
        if (dmg < 1) dmg = 1;
        if (dmg > 1000) dmg = 1000;
        int sk = skill != 0 ? 1 : 0;
        int jp = jump != 0 ? 1 : 0;
        try {
            nativeSync(hp, speed, dmg, sk, jp);
        } catch (Throwable ignored) { }
    }

    public static void clearAll() {
        applyState(0, 1, 1, 0, 0);
    }
}
