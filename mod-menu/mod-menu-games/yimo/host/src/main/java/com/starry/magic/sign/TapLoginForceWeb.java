package com.starry.magic.sign;

import android.app.Activity;
import android.content.Intent;
import android.util.Log;

import java.lang.reflect.Field;
import java.lang.reflect.Method;

/**
 * 伊莫 1.2.0 私有 TapTap 网页登录路由：仅由本游戏私有宿主在 Activity 生命周期回调调用。
 * 运行时新 SDK 的 TapTapLoginActivity 在 onCreate 前把 LoginRequest.loginType 改为 embedded_web，
 * onCreate 后若仍非 WebLoginFragment，则调用 SDK 自带 fallbackToWeb 兜底。
 */
public final class TapLoginForceWeb {
    private static final String TAG = "StarryTapLogin";
    private static final String LOGIN_ACTIVITY_IMPL = "com.taptap.sdk.login.impl.ui.activity.TapTapLoginActivity";
    private static final String REQUEST_EXTRA = "com_taptap_sdk_login_request";
    private static final String FRAGMENT_TAG = "com_taptap_sdk_login_fragment";
    private static final String WEB_LOGIN_FRAGMENT = "com.taptap.sdk.login.impl.ui.fragment.WebLoginFragment";

    private TapLoginForceWeb() { }

    public static void onPreCreated(Activity activity) {
        if (!isTarget(activity)) return;
        try {
            Intent intent = activity.getIntent();
            if (intent == null) return;
            Object request = intent.getParcelableExtra(REQUEST_EXTRA);
            if (request == null) {
                Log.i(TAG, "new-impl no request extra (retry via created)");
                return;
            }
            Field field = findField(request.getClass(), "loginType");
            if (field == null) {
                Log.w(TAG, "LoginRequest.loginType field missing");
                return;
            }
            field.setAccessible(true);
            Object current = field.get(request);
            if (!"embedded_web".equals(current)) {
                field.set(request, "embedded_web");
                Log.i(TAG, "new-impl request loginType " + current + " -> embedded_web (preCreated)");
            }
        } catch (Throwable t) {
            Log.e(TAG, "force web preCreated failed", t);
        }
    }

    public static void onCreated(Activity activity) {
        if (!isTarget(activity)) return;
        try {
            Field requestField = findField(activity.getClass(), "request");
            if (requestField == null) {
                Log.w(TAG, "TapTapLoginActivity.request field missing");
                return;
            }
            requestField.setAccessible(true);
            Object request = requestField.get(activity);
            if (request == null) {
                Log.w(TAG, "new-impl request field null");
                return;
            }
            Object fm = activity.getFragmentManager();
            if (fm != null) {
                Method find = fm.getClass().getMethod("findFragmentByTag", String.class);
                Object fragment = find.invoke(fm, FRAGMENT_TAG);
                String className = fragment != null ? fragment.getClass().getName() : null;
                if (WEB_LOGIN_FRAGMENT.equals(className)) {
                    Log.i(TAG, "new-impl already WebLoginFragment");
                    return;
                }
                Log.i(TAG, "new-impl fragment=" + className + " -> fallbackToWeb");
            }
            Method fallback = activity.getClass().getMethod("fallbackToWeb", request.getClass());
            fallback.invoke(activity, request);
        } catch (Throwable t) {
            Log.e(TAG, "force web created failed", t);
        }
    }

    private static boolean isTarget(Activity activity) {
        return activity != null && LOGIN_ACTIVITY_IMPL.equals(activity.getClass().getName());
    }

    private static Field findField(Class<?> type, String name) {
        for (Class<?> current = type; current != null; current = current.getSuperclass()) {
            try {
                return current.getDeclaredField(name);
            } catch (NoSuchFieldException ignored) { }
        }
        return null;
    }
}
