package com.starry.magic.yszx;

import android.app.Application;
import android.app.AppComponentFactory;
import android.util.Log;

/**
 * 勇士之心 1.0.7 专用 appComponentFactory —— 只做一件事：在框架实例化 Application 之前
 * 挂载运行时签名伪装（killer dex，让本进程 PackageManager 返回官方证书）。
 *
 * <p>为什么必须在这里：壳 libsecret.so 在 attachBaseContext 阶段（早于任何 ContentProvider）
 * 读运行时签名做校验/派生密钥；改签后只有让 PackageManager 回官方证书才成立。
 * 这是 Android 提供的官方早于 Application 的入口（API 28+）。
 *
 * <p>不做的：不启动看门狗、不写壳的状态字、不替换 Application、不接管其它组件 ——
 * Activity/Provider/Service/Receiver 全部走 AppComponentFactory 的框架默认实现。
 */
public class YszxAppComponentFactory extends AppComponentFactory {
    private static final String TAG = "YszxAppFactory";
    private static final String KILLER_CLASS = "bin.mt.signature.KillerApplication193";
    private static volatile boolean sKillerMounted;

    public static synchronized boolean mountSignatureKiller(ClassLoader cl) {
        if (sKillerMounted) return true;
        try {
            Class.forName(KILLER_CLASS, true, cl);
            sKillerMounted = true;
            Log.i(TAG, "SignatureKiller mounted");
            return true;
        } catch (Throwable t) {
            Log.w(TAG, "SignatureKiller unavailable: " + t.getClass().getSimpleName());
            return false;
        }
    }

    @Override
    public Application instantiateApplication(ClassLoader cl, String className)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        mountSignatureKiller(cl);
        return super.instantiateApplication(cl, className);
    }
}