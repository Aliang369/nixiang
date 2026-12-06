package com.starry.magic.games.jjdm;

import android.app.Activity;

import com.starry.magic.core.GameHook;
import com.starry.magic.core.TapTapWebLogin;

/**
 * 境界刀鸣（com.blade.bd）— 强制 TapTap 内嵌网页登录。
 *
 * <p>登录请求由包内 TapSDK 4.9.6 的 {@code TapTapLoginActivity} 解析，
 * 本类只在 Activity 创建前把 request 的 loginType 改成 embedded_web，
 * 并在创建后做一次 fallbackToWeb 兜底。
 */
public final class GameHookImpl implements GameHook {
    private static final String PKG = "com.blade.bd";

    @Override
    public void onActivityPreCreated(Activity activity) {
        if (isTarget(activity)) TapTapWebLogin.onPreCreated(activity);
    }

    @Override
    public void onActivityCreated(Activity activity) {
        if (isTarget(activity)) TapTapWebLogin.onCreated(activity);
    }

    @Override
    public String targetPackage() {
        return PKG;
    }

    private static boolean isTarget(Activity activity) {
        return activity != null && PKG.equals(activity.getPackageName());
    }
}
