package com.starry.magic.games.lsxyly;

import com.starry.magic.core.GameHook;

/**
 * 蓝色星原：旅谣（com.manjuu.promilia / game_id lsxyly）SPI 实现。
 *
 * <p>交付形态：零条目增删 + 三 dex 等长覆盖 + 签名块（ID {@code LSXY}）自带 payload，
 * so 由 {@code CargoBoot.start()} 用 {@code System.load(绝对路径)} 加载，
 * <b>不占用 lib/ 槽位</b> ⇒ 刻意不声明 {@code usesPackagedSoAlias()}（接口默认 false）。
 *
 * <p>历史误配（2026-12-01 修正）：本类曾 override 成 {@code packagedSoAliasName()="perfdog_unity"}，
 * 但本形态 lib/ 里没有该 so ⇒ 每次启动 {@code StarryNativeLoad} 都白做一次 loadLibrary 并打
 * {@code loadLibrary perfdog_unity failed} 告警，误导排障。ACE 禁止在 lib/ 新增条目这条约束
 * 依然成立（新增即 libtprt SIGSEGV），只是本形态无需借此通道。
 */
public final class GameHookImpl implements GameHook {

    @Override
    public String targetPackage() {
        return "com.manjuu.promilia";
    }
}
