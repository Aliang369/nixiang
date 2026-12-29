package com.starry.menu.host;

import android.content.Context;
import android.content.SharedPreferences;

import com.starry.menu.host.guard.GuardCacheStore;
import com.starry.menu.model.AccountSnapshot;

import org.json.JSONObject;

/** 账号登录态/资料的加密缓存（GuardCacheStore scope=account）；device_id 与 auth.game_id 仍保留明文 prefs。 */
final class GuardAccountCache {
    private static final String SCOPE = "account";
    private static final String LEGACY_PREFS = "starlight_account";
    private GuardAccountCache() { }

    static JSONObject read(Context context) {
        try {
            String raw = GuardCacheStore.readString(context, SCOPE);
            if (raw == null || raw.isEmpty()) return null;
            return new JSONObject(raw);
        } catch (Throwable t) {
            return null;
        }
    }

    static String token(Context context) {
        JSONObject obj = read(context);
        return obj == null ? "" : obj.optString("token", "");
    }

    static void save(Context context, String token, AccountSnapshot s) {
        try {
            JSONObject obj = new JSONObject();
            obj.put("token", token == null ? "" : token);
            obj.put("user_id", s.userId());
            obj.put("username", s.username());
            obj.put("nickname", s.nickname());
            obj.put("email", s.email());
            obj.put("avatar_url", s.avatarUrl());
            obj.put("points", s.points());
            obj.put("vip_level", s.vipLevel());
            obj.put("vip_name", s.vipName());
            obj.put("vip_exp_date", s.vipExpDate());
            GuardCacheStore.writeString(context, SCOPE, obj.toString());
            clearLegacyAccountFields(context);
        } catch (Throwable ignored) { }
    }

    static void updateProfile(Context context, int points, int vipLevel, String vipName) {
        try {
            JSONObject obj = read(context);
            if (obj == null) return;
            obj.put("points", Math.max(0, points));
            obj.put("vip_level", Math.max(0, vipLevel));
            obj.put("vip_name", vipName == null ? "" : vipName);
            GuardCacheStore.writeString(context, SCOPE, obj.toString());
        } catch (Throwable ignored) { }
    }

    static void clear(Context context) {
        GuardCacheStore.clear(context, SCOPE);
        clearLegacyAccountFields(context);
    }

    private static void clearLegacyAccountFields(Context context) {
        try {
            SharedPreferences prefs = context.getSharedPreferences(LEGACY_PREFS, Context.MODE_PRIVATE);
            prefs.edit()
                    .remove("session.token")
                    .remove("account.user_id")
                    .remove("account.username")
                    .remove("account.nickname")
                    .remove("account.email")
                    .remove("account.avatar_url")
                    .remove("account.points")
                    .remove("account.vip_level")
                    .remove("account.vip_name")
                    .remove("account.vip_exp_date")
                    .commit();
        } catch (Throwable ignored) { }
    }
}
