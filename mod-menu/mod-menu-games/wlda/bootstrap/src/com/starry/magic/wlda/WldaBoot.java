package com.starry.magic.wlda;

import android.content.Context;

/** 蔚蓝档案薄引导入口：由 WldaCargo 在 framework.dex 中反射调用。 */
public final class WldaBoot {
    private WldaBoot() { }

    public static void bootstrap(Context context) {
        WldaPayloadLoader.bootstrap(context);
        WldaPayloadLoader.enter();
    }
}
