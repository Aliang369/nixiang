package com.starry.magic.games.blfx;

import android.app.Activity;

import com.starry.magic.core.GameHook;
import com.starry.magic.sign.TapLoginForceWeb;

/**
 * 爆裂防线（{@code com.muyegame.blfx}，game_id = {@code blfx}）—— TapTap 改签包强制内嵌网页登录。
 *
 * <p><b>为什么需要这个类</b>：本作 TapSDK 走新版路径（{@code LoginTypes} /
 * {@code DefaultTapLoginFragmentProvider}），星光包已用 {@code CN=StarryMagic} 重签，
 * 客户端 SSO 会以 signature not match 拒绝，必须把登录钉死在内嵌 WebView。
 *
 * <p><b>与 dex 改包法的关系</b>：登录/验签门闩由 {@code classes.dex} 四处 smali 补丁承担
 * （{@code GatekeeperRepository} 门闩恒 true + 弹窗 no-op、{@code provide} 恒 WEB 分支、
 * {@code isClientLogin} 恒 false）。本 SPI 只做 Activity 生命周期侧的兜底，不重复改包逻辑，
 * 也不承担登录分流主路径。
 *
 * <p><b>写在哪里</b>（2026-11-11 框架收口）：{@code com.starry.magic.games.<game_id>.GameHookImpl}，
 * 由 {@code GameHooks.resolve()} 按约定名反射装载；{@code TapLoginForceWeb} 已无包名白名单。
 */
public final class GameHookImpl implements GameHook {

    /** 爆裂防线 TapTap 渠道包名。 */
    private static final String PKG = "com.muyegame.blfx";

    /** {@code Activity.onCreate} 之前 —— handler 遍历尚未发生，窗口正好。 */
    @Override
    public void onActivityPreCreated(Activity activity) {
        if (!isTarget(activity)) return;
        TapLoginForceWeb.onPreCreated(activity);
    }

    /** {@code Activity.onCreate} 之后 —— 新版 fallbackToWeb 兜底与 API&lt;29 清洗。 */
    @Override
    public void onActivityCreated(Activity activity) {
        if (!isTarget(activity)) return;
        TapLoginForceWeb.onCreated(activity);
    }

    /** 独立助手形态下告诉框架目标是哪个包（注入形态用不到，但保持与 SPI 契约一致）。 */
    @Override
    public String targetPackage() {
        return PKG;
    }

    /**
     * 自己的包自己判断 —— SPI 契约要求实现类能承受「不该被调到」的调用
     * （别的游戏也加载本类时不得产生副作用）。
     */
    private static boolean isTarget(Activity activity) {
        return activity != null && PKG.equals(activity.getPackageName());
    }
}
