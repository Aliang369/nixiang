package com.starry.magic.sign;

import android.app.Activity;
import android.app.AppComponentFactory;
import android.app.Application;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.ContentProvider;
import android.content.Intent;
import android.util.Log;

/**
 * 魂坠深境早启动工厂：保留易盾官方 Application 和 androidx 原厂工厂，只把签名替换延后到
 * GuardBoot 与 GuardRuntime 读取真实星光证书之后，由私有 overlay 主动挂载。
 */
public class StarryAppComponentFactory extends AppComponentFactory {
    private static final String TAG = "StarryAppFactory";
    private static final String ORIGINAL_FACTORY = "androidx.core.app.CoreComponentFactory";
    private static final String KILLER_CLASS = "bin.mt.signature.KillerApplication193";
    private static volatile boolean killerMounted;

    /** 必须晚于 GuardBoot 验签与 GuardRuntime.init，早于游戏 Activity 与 TapTap 登录取签名。 */
    public static synchronized void mountSignatureKiller(ClassLoader cl) {
        if (killerMounted) return;
        try {
            Class.forName(KILLER_CLASS, true, cl);
            killerMounted = true;
            Log.i(TAG, "SignatureKiller mounted: PackageInfo.CREATOR replaced, PM/Parcel caches cleared");
        } catch (Throwable t) {
            Log.i(TAG, "SignatureKiller mount failed: " + t);
        }
    }

    private volatile AppComponentFactory delegate;

    private AppComponentFactory delegate(ClassLoader cl) {
        AppComponentFactory current = delegate;
        if (current != null) return current;
        synchronized (this) {
            current = delegate;
            if (current != null) return current;
            try {
                current = (AppComponentFactory) Class.forName(ORIGINAL_FACTORY, true, cl)
                        .getDeclaredConstructor().newInstance();
                delegate = current;
                return current;
            } catch (Throwable t) {
                Log.w(TAG, "original factory unavailable, using framework default", t);
                return null;
            }
        }
    }

    @Override
    public Application instantiateApplication(ClassLoader cl, String className)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        AppComponentFactory original = delegate(cl);
        return original != null ? original.instantiateApplication(cl, className)
                : super.instantiateApplication(cl, className);
    }

    @Override
    public Activity instantiateActivity(ClassLoader cl, String className, Intent intent)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        AppComponentFactory original = delegate(cl);
        return original != null ? original.instantiateActivity(cl, className, intent)
                : super.instantiateActivity(cl, className, intent);
    }

    @Override
    public ContentProvider instantiateProvider(ClassLoader cl, String className)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        AppComponentFactory original = delegate(cl);
        return original != null ? original.instantiateProvider(cl, className)
                : super.instantiateProvider(cl, className);
    }

    @Override
    public BroadcastReceiver instantiateReceiver(ClassLoader cl, String className, Intent intent)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        AppComponentFactory original = delegate(cl);
        return original != null ? original.instantiateReceiver(cl, className, intent)
                : super.instantiateReceiver(cl, className, intent);
    }

    @Override
    public Service instantiateService(ClassLoader cl, String className, Intent intent)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        AppComponentFactory original = delegate(cl);
        return original != null ? original.instantiateService(cl, className, intent)
                : super.instantiateService(cl, className, intent);
    }
}
