package com.starry.magic.boot;

import android.content.Context;
import android.util.Log;

/** S0 临时占位：正式形态由星光框架 framework.dex 提供同名类。 */
public final class CargoBoot {
    private CargoBoot() {}

    public static void start(Context ctx, String dir) {
        Log.i("StarryBoot", "ZSPMS-S0 boot ok dir=" + dir
                + " pid=" + android.os.Process.myPid()
                + " pkg=" + (ctx == null ? "null" : ctx.getPackageName()));
    }
}
