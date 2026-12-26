package com.starry.magic.yqqs;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;
import java.util.Map;

/** 直接改 Unity 底层 SharedPreferences（com.ChillyRoom.DungeonShooter.v2.playerprefs）。
 *  新 mod-menu 私有引导类：随 classes7.dex 注入，由 YqqsPayloadLoader 在 hook 加载后 start()。
 *  资源键：gems/last_gems/var_gems、furniture_fish_chips、ad_coin_count、reborn_card。 */
public final class UiBridge {
    private static final String TAG = "YqqsUiBridge";
    private static final String PREFS = "com.ChillyRoom.DungeonShooter.v2.playerprefs";
    private static Context sApp;
    private static String sPrefix;
    private static int sOrigGems, sOrigLast, sOrigVar, sOrigFish, sOrigAd, sOrigReborn;
    private static boolean sCaptured;

    public static native void register();

    public static void start(Context ctx) {
        sApp = ctx.getApplicationContext();
        register();
        Log.i(TAG, "ui bridge registered (SharedPreferences mode)");
    }

    private static int getInt(SharedPreferences sp, String key, int def) {
        try { return sp.getInt(key, def); } catch (Throwable t) { return def; }
    }

    public static String applyGems(int value) {
        if (sApp == null) return "noctx";
        SharedPreferences sp = sApp.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        if (!sCaptured) {
            Map<String, ?> all = sp.getAll();
            String prefix = null;
            for (String k : all.keySet()) {
                if (!k.endsWith("_gems")) continue;
                if (k.endsWith("_last_gems") || k.endsWith("_var_gems") || k.contains("cumulative")) continue;
                if (!(all.get(k) instanceof Integer)) continue;
                String p = k.substring(0, k.length() - 4);
                if (all.containsKey(p + "last_gems") && all.containsKey(p + "var_gems")) { prefix = p; break; }
            }
            if (prefix == null) return "noprefix keys=" + all.size();
            sPrefix = prefix;
            sOrigGems = getInt(sp, prefix + "gems", 0);
            sOrigLast = getInt(sp, prefix + "last_gems", 0);
            sOrigVar = getInt(sp, prefix + "var_gems", 0);
            sOrigFish = getInt(sp, prefix + "furniture_fish_chips", 0);
            sOrigAd = getInt(sp, prefix + "ad_coin_count", 0);
            sOrigReborn = getInt(sp, prefix + "reborn_card", 0);
            sCaptured = true;
            Log.i(TAG, "prefs capture prefix=" + prefix + " orig gems=" + sOrigGems + "/" + sOrigLast + "/" + sOrigVar
                    + " fish=" + sOrigFish + " ad=" + sOrigAd + " reborn=" + sOrigReborn);
        }
        int g = getInt(sp, sPrefix + "gems", 0);
        int l = getInt(sp, sPrefix + "last_gems", 0);
        int v = getInt(sp, sPrefix + "var_gems", 0);
        int fish = getInt(sp, sPrefix + "furniture_fish_chips", 0);
        int ad = getInt(sp, sPrefix + "ad_coin_count", 0);
        int reborn = getInt(sp, sPrefix + "reborn_card", 0);
        final int other = 9999;
        if (g == value && l == value && v == 0 && fish == other && ad == other && reborn == other) return "same";
        SharedPreferences.Editor ed = sp.edit();
        ed.putInt(sPrefix + "gems", value);
        ed.putInt(sPrefix + "last_gems", value);
        ed.putInt(sPrefix + "var_gems", 0);
        ed.putInt(sPrefix + "furniture_fish_chips", other);
        ed.putInt(sPrefix + "ad_coin_count", other);
        ed.putInt(sPrefix + "reborn_card", other);
        boolean ok = ed.commit();
        return ok ? ("ok " + sPrefix + "gems=" + value + " other=" + other) : "commit false";
    }

    public static String restoreGems() {
        if (sApp == null || !sCaptured) return "nothing";
        SharedPreferences sp = sApp.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        SharedPreferences.Editor ed = sp.edit();
        ed.putInt(sPrefix + "gems", sOrigGems);
        ed.putInt(sPrefix + "last_gems", sOrigLast);
        ed.putInt(sPrefix + "var_gems", sOrigVar);
        ed.putInt(sPrefix + "furniture_fish_chips", sOrigFish);
        ed.putInt(sPrefix + "ad_coin_count", sOrigAd);
        ed.putInt(sPrefix + "reborn_card", sOrigReborn);
        boolean ok = ed.commit();
        sCaptured = false;
        return ok ? ("ok restore gems=" + sOrigGems) : "commit false";
    }
}
