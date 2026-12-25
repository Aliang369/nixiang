package com.starry.magic.hlsd;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.pm.PackageInfo;
import android.content.pm.Signature;
import android.os.Build;
import android.util.Log;

import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.lang.reflect.Proxy;
import java.util.Map;

/**
 * 运行时签名回灌（与斌哥 WBBridge.installSigSpoof 同原理）：
 * 官方证书 DER → 动态代理 IPackageManager，把 com.xd.t3game 的 PackageInfo.signatures / signingInfo
 * 改写成官方值；Application 与 Activity 两个 context 都换。
 * 必须在 GuardBoot / GuardRuntime 读真实宿主证书之后调用。
 */
public final class HlsdSigSpoof {
    private static final String TAG = "HlsdSig";
    private static final String TARGET_PKG = "com.xd.t3game";
    private static final String OFFICIAL_DER_HEX = "308203773082025fa00302010202047a59f318300d06092a864886f70d01010b0500306c3110300e06035504061307556e6b6e6f776e3110300e06035504081307556e6b6e6f776e3110300e06035504071307556e6b6e6f776e3110300e060355040a1307556e6b6e6f776e3110300e060355040b1307556e6b6e6f776e3110300e06035504031307556e6b6e6f776e301e170d3230313032303035333534365a170d3438303330373035333534365a306c3110300e06035504061307556e6b6e6f776e3110300e06035504081307556e6b6e6f776e3110300e06035504071307556e6b6e6f776e3110300e060355040a1307556e6b6e6f776e3110300e060355040b1307556e6b6e6f776e3110300e06035504031307556e6b6e6f776e30820122300d06092a864886f70d01010105000382010f003082010a0282010100c72d4c284e67783e0e95b785420c8df6cf13c0d94181824d3e1bf1448a4c05135c5fe19ba91e707f476fd38da1c1e39eb4c4e5ed5a71ac83f913200e146bf1a434c8dc45dc8ded6cf327b4354702a2c87c66c22450f57a0272356d67d10538693c5ba7ffc692cccad112c10724e218b483ca67cb730f2bdca7e85204b404701c497897030faa53a78791b73e20b5b4e2f2b89312d18b917c124dbc6ae2986778879f600d448d6f215f324935e3c45c40e5e309ac99d793a41b4a82af10933eb6309e3867120942303e5eb0aea3801b168bd933a768ed49616dbd3a3a73ae10669216a84d24df7c31493010982aaeb2fa9f0240ed4b0551f00bfe0ecdb0cc67bd0203010001a321301f301d0603551d0e0416041482a6af47306eb79abce28e48c5db83c16adaf1aa300d06092a864886f70d01010b05000382010100ba8601b82151889020073a08ccb250c8bcb99c685782e9643b1a19dd9054960e751b5af69f07356f8bc7cab858f0e2d073780d874c6ff460d2fd8fa6e4bde81632f9c1f6bc0b0f4651ec30a98dbbe96210a4aa64016e1b9915d2c2912f85524870ab4db5d603a9b13ff86d55332ab3db7213fa1c763cbd477ffc897cb81b062d8a408862c153f99cfa3a113785c4a6de94ce3ad70af0cf0034291ff8f848d179e78319efbb90812999cacf81915f4548f6fd78165169a1125fcd1b3696b20bb816ece76bc61482d22d4bad8de5adb213cc4c62fc160252e19575b6caeb32314a1e42004b2393f5eb603137af825530d6c15ef4f79b154e24c28732849a7f5807";
    private static boolean sHooked;

    private HlsdSigSpoof() { }

    public static synchronized void install(Context appContext, Context activityContext) {
        if (sHooked) return;
        try {
            if (Build.VERSION.SDK_INT >= 28) unlockHiddenApi();
            disablePkgCache();
            Signature officialSig = new Signature(hexToBytes(OFFICIAL_DER_HEX));
            Class<?> at = Class.forName("android.app.ActivityThread");
            Method current = at.getDeclaredMethod("currentActivityThread");
            current.setAccessible(true);
            Object thread = current.invoke(null);
            if (thread == null) { Log.w(TAG, "no ActivityThread"); return; }
            Field pmField = at.getDeclaredField("sPackageManager");
            pmField.setAccessible(true);
            Object origPm = pmField.get(thread);
            if (origPm == null) { Log.w(TAG, "no sPackageManager"); return; }
            Class<?> iCls = Class.forName("android.content.pm.IPackageManager");
            Object proxy = Proxy.newProxyInstance(iCls.getClassLoader(), new Class<?>[]{iCls},
                    new PmHandler(origPm, TARGET_PKG, officialSig));
            pmField.set(thread, proxy);
            patchPmForContext(appContext, proxy);
            if (activityContext != null && activityContext != appContext) patchPmForContext(activityContext, proxy);
            disablePkgCache();
            sHooked = true;
            Log.i(TAG, "sig spoof installed");
        } catch (Throwable t) {
            Log.w(TAG, "sig spoof failed: " + t);
        }
    }

    private static final class PmHandler implements InvocationHandler {
        private final Object origPm;
        private final String targetPkg;
        private final Signature officialSig;

        PmHandler(Object origPm, String targetPkg, Signature officialSig) {
            this.origPm = origPm;
            this.targetPkg = targetPkg;
            this.officialSig = officialSig;
        }

        @Override
        public Object invoke(Object proxy, Method method, Object[] args) throws Throwable {
            try {
                Object r = method.invoke(origPm, args);
                if (r instanceof PackageInfo) patchPackageInfo((PackageInfo) r, targetPkg, officialSig);
                return r;
            } catch (InvocationTargetException e) {
                Throwable cause = e.getCause();
                if (cause != null) throw cause;
                throw e;
            }
        }
    }

    private static void patchPackageInfo(PackageInfo info, String pkg, Signature sig) {
        if (info == null || pkg == null || info.packageName == null || !pkg.equals(info.packageName)) return;
        Signature[] arr = new Signature[]{sig};
        try { if (info.signatures != null) info.signatures = arr; } catch (Throwable ignored) { }
        if (Build.VERSION.SDK_INT >= 28 && info.signingInfo != null) {
            try {
                Object details = getFieldBestEffort(info.signingInfo, "mSigningDetails");
                if (details != null) {
                    setFieldBestEffort(details, "signatures", arr);
                    setFieldBestEffort(details, "mSignatures", arr);
                    setFieldBestEffort(details, "pastSigningCertificates", null);
                    setFieldBestEffort(details, "mPastSigningCertificates", null);
                }
            } catch (Throwable ignored) { }
        }
    }

    private static void patchPmForContext(Context context, Object proxy) {
        if (context == null || proxy == null) return;
        try {
            Object pm = context.getPackageManager();
            if (pm != null) setFieldBestEffort(pm, "mPM", proxy);
        } catch (Throwable ignored) { }
        if (context instanceof ContextWrapper) {
            try {
                Context base = ((ContextWrapper) context).getBaseContext();
                if (base != null && base != context) patchPmForContext(base, proxy);
            } catch (Throwable ignored) { }
        }
    }

    private static Object getFieldBestEffort(Object obj, String name) {
        if (obj == null) return null;
        Class<?> c = obj.getClass();
        while (c != null && c != Object.class) {
            try {
                Field f = c.getDeclaredField(name);
                f.setAccessible(true);
                return f.get(obj);
            } catch (Throwable ignored) { }
            c = c.getSuperclass();
        }
        return null;
    }

    private static boolean setFieldBestEffort(Object obj, String name, Object value) {
        if (obj == null) return false;
        Class<?> c = obj.getClass();
        while (c != null && c != Object.class) {
            try {
                Field f = c.getDeclaredField(name);
                f.setAccessible(true);
                f.set(obj, value);
                return true;
            } catch (Throwable ignored) { }
            c = c.getSuperclass();
        }
        return false;
    }

    private static void disablePkgCache() {
        try {
            Class<?> pmCls = Class.forName("android.content.pm.PackageManager");
            try {
                Method m = pmCls.getDeclaredMethod("disableLocal");
                m.setAccessible(true);
                m.invoke(null);
            } catch (Throwable ignored) { }
            Class<?> c = Class.forName("android.app.ApplicationPackageManager");
            while (c != null && c != Object.class) {
                Field[] fields;
                try { fields = c.getDeclaredFields(); } catch (Throwable t) { fields = new Field[0]; }
                for (Field f : fields) {
                    try {
                        if (!Modifier.isStatic(f.getModifiers())) continue;
                        if (!f.getName().contains("Cache")) continue;
                        f.setAccessible(true);
                        Object v = f.get(null);
                        if (v == null) continue;
                        try {
                            Method m = v.getClass().getMethod("disableLocal");
                            m.setAccessible(true);
                            m.invoke(v);
                        } catch (Throwable t1) {
                            try {
                                Class<?> sup = v.getClass().getSuperclass();
                                if (sup != null) {
                                    Method m = sup.getDeclaredMethod("disableLocal");
                                    m.setAccessible(true);
                                    m.invoke(v);
                                }
                            } catch (Throwable ignored) { }
                        }
                        setFieldBestEffort(v, "mDisabled", Boolean.TRUE);
                        Object cache = getFieldBestEffort(v, "mCache");
                        if (cache instanceof Map) ((Map) cache).clear();
                    } catch (Throwable ignored) { }
                }
                c = c.getSuperclass();
            }
        } catch (Throwable ignored) { }
        try {
            Class<?> pc = Class.forName("android.app.PropertyInvalidatedCache");
            Field f = pc.getDeclaredField("sEnabled");
            f.setAccessible(true);
            f.set(null, Boolean.FALSE);
        } catch (Throwable ignored) { }
    }

    private static void unlockHiddenApi() {
        try {
            Method forName = Class.class.getDeclaredMethod("forName", String.class);
            Method getDeclaredMethod = Class.class.getDeclaredMethod("getDeclaredMethod", String.class, Class[].class);
            Class<?> vmRuntime = (Class<?>) forName.invoke(null, "dalvik.system.VMRuntime");
            Method getRuntime = (Method) getDeclaredMethod.invoke(vmRuntime, "getRuntime", new Class[0]);
            Method setExemptions = (Method) getDeclaredMethod.invoke(vmRuntime, "setHiddenApiExemptions", new Class[]{String[].class});
            Object runtime = getRuntime.invoke(null);
            setExemptions.invoke(runtime, new Object[]{new String[]{"L"}});
        } catch (Throwable ignored) { }
    }

    private static byte[] hexToBytes(String s) {
        int n = s.length() / 2;
        byte[] out = new byte[n];
        for (int i = 0; i < n; i++) {
            out[i] = (byte) ((Character.digit(s.charAt(i * 2), 16) << 4) | Character.digit(s.charAt(i * 2 + 1), 16));
        }
        return out;
    }
}
