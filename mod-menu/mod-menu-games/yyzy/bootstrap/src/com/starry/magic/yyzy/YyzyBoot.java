package com.starry.magic.yyzy;

import android.content.Context;

/** 启动入口：由官方 GiantSDKActivity.onCreate 开头三句静态调用（与斌哥 Cargo.bootstrap/enter/afterBg 同位置）。 */
public final class YyzyBoot {
    private YyzyBoot() { }

    public static void bootstrap(Context context) {
        YyzyPayloadLoader.bootstrap(context);
    }

    public static void enter(Context context) {
        YyzyPayloadLoader.enter();
    }

    public static void afterBg(Context context) {
        YyzyPayloadLoader.afterBg();
    }
}