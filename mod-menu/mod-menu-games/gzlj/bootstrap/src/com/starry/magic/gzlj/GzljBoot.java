package com.starry.magic.gzlj;

import android.content.Context;

/** ACE 兼容薄引导入口：由官方 App.onCreate 开头调用。 */
public final class GzljBoot {
    private GzljBoot() { }

    public static void bootstrap(Context context) {
        GzljPayloadLoader.bootstrap(context);
        GzljPayloadLoader.enter();
    }
}
