package com.starry.magic.games.lsxytly;

import com.starry.magic.core.GameHook;

/**
 * 蓝色星原：旅谣（com.manjuu.promilia / game_id lsxytly）SPI 实现。
 *
 * <p>ACE（libtersafe2/libtprt/libt ersafe2）禁止在 lib/ 新增条目 —— 实测新增任一 so 即
 * libtprt SIGSEGV；因此星光 so 以等长替换的方式占用游戏内一个从未被引用的 so 槽位
 * lib/arm64-v8a/libperfdog_unity.so（perfdog_unity 在 dex 与 global-metadata 中引用数均为 0）。
 */
public final class GameHookImpl implements GameHook {

    @Override
    public boolean usesPackagedSoAlias() {
        return true;
    }

    @Override
    public String packagedSoAliasName() {
        return "perfdog_unity";
    }

    @Override
    public String targetPackage() {
        return "com.manjuu.promilia";
    }
}
