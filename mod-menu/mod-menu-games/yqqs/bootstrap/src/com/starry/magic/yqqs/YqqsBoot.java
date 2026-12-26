package com.starry.magic.yqqs;

import android.content.Context;

/** ACE 兼容薄引导入口：由官方 BasePlayerApplication.onCreate 开头调用（与旧 8.8.1 Cargo.bootstrap 同位置）。 */
public final class YqqsBoot {
    private YqqsBoot() { }

    public static void bootstrap(Context context) {
        YqqsPayloadLoader.bootstrap(context);
        YqqsPayloadLoader.enter();
    }
}
