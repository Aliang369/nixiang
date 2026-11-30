package com.starry.magic.games.mnsgc;

import android.content.Context;
import java.io.File;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;

/**
 * 免广告门控：从框架状态镜像 filesDir/starry_state.txt 读取第 1 项（featureList 下标 1）。
 * 状态文件由 com.starry.magic.menu.StateMirror 写入，8 个整数、空格分隔。
 * 读不到文件时默认 true（免广告），保证异常情况不把广告放出来。
 */
public final class AdGate {

    private static final String FILE = "starry_state.txt";
    private static final int IDX_NOAD = 1;

    private AdGate() {}

    public static boolean noAd(Context ctx) {
        try {
            if (ctx == null) return true;
            File f = new File(ctx.getFilesDir(), FILE);
            if (!f.isFile()) return true;
            byte[] buf = new byte[128];
            FileInputStream in = new FileInputStream(f);
            int n = in.read(buf);
            in.close();
            if (n <= 0) return true;
            String s = new String(buf, 0, n, StandardCharsets.UTF_8).trim();
            String[] t = s.split("[ \t\r\n]+");
            if (t.length <= IDX_NOAD) return true;
            return !"0".equals(t[IDX_NOAD].trim());
        } catch (Throwable e) {
            return true;
        }
    }
}
