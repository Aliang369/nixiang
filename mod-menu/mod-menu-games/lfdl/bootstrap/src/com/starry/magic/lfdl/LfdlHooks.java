package com.starry.magic.lfdl;

import android.os.SystemClock;
import android.util.Log;

import java.io.File;
import java.util.concurrent.atomic.AtomicIntegerArray;

/** 流放地牢菜单状态桥：由私有菜单宿主写入，后台线程在 Cocos 游戏线程同步到 JS。 */
public final class LfdlHooks {
    private static final String TAG = "Lfdl";
    private static final Object START_LOCK = new Object();
    private static final AtomicIntegerArray RET = new AtomicIntegerArray(5);
    private static final AtomicIntegerArray VAL = new AtomicIntegerArray(4);
    private static volatile boolean sStarted;
    private static native void nativeSync(int dmg, int inv, int speed, int noad, int ik);
    private static native String nativePatchJs();

    static {
        VAL.set(1, 1);
        VAL.set(2, 1);
    }

    private LfdlHooks() { }

    public static void applyState(int dmg, int inv, int speed, int noad, int ik) {
        int d = dmg < 1 ? 1 : (dmg > 1000 ? 1000 : dmg);
        int sp = speed < 1 ? 1 : (speed > 5 ? 5 : speed);
        RET.set(0, inv != 0 ? 1 : 0);
        RET.set(1, d > 1 ? 1 : 0);
        RET.set(2, sp > 1 ? 1 : 0);
        RET.set(3, noad != 0 ? 1 : 0);
        RET.set(4, ik != 0 ? 1 : 0);
        VAL.set(1, d);
        VAL.set(2, sp);
        try {
            nativeSync(d, inv != 0 ? 1 : 0, sp, noad != 0 ? 1 : 0, ik != 0 ? 1 : 0);
        } catch (Throwable ignored) {
        }
        ensureStarted();
        pushState();
    }

    public static void clearAll() {
        for (int i = 0; i < 5; i++) RET.set(i, 0);
        VAL.set(1, 1);
        VAL.set(2, 1);
        try {
            nativeSync(1, 0, 1, 0, 0);
        } catch (Throwable ignored) {
        }
        pushState();
    }

    public static void logStatus(String msg) {
        Log.i(TAG, msg == null ? "" : msg);
    }

    private static void ensureStarted() {
        if (sStarted) return;
        synchronized (START_LOCK) {
            if (sStarted) return;
            sStarted = true;
            Log.i(TAG, "[Lfdl] init ok switch=menu");
            Thread worker = new Thread(new Runnable() {
                @Override public void run() { workerLoop(); }
            }, "LfdlBridge");
            worker.setDaemon(true);
            worker.start();
        }
    }

    private static String assignments() {
        int dmg = VAL.get(1);
        int speed = VAL.get(2);
        return "s.ret[0]=" + RET.get(0)
                + ";s.ret[1]=" + (dmg > 1 ? 1 : 0)
                + ";s.ret[2]=" + (speed > 1 ? 1 : 0)
                + ";s.ret[3]=" + RET.get(3)
                + ";s.ret[4]=" + RET.get(4)
                + ";s.val[1]=" + dmg
                + ";s.val[2]=" + speed + ";";
    }

    private static String bootJs() {
        return "(function(){var G=(typeof globalThis!=='undefined')?globalThis:window;"
                + "var s=G.__starryLfdlState=G.__starryLfdlState||{};s.ret=s.ret||[];s.val=s.val||[];"
                + assignments()
                + "var M={};function on(i){return !!s.ret[i];}function val(i){var v=s.val[i]|0;return v>0?v:1;}"
                + "Object.defineProperty(M,'feature1',{get:function(){return on(0);}});"
                + "Object.defineProperty(M,'feature2',{get:function(){return on(1);}});"
                + "Object.defineProperty(M,'feature3',{get:function(){return on(2);}});"
                + "Object.defineProperty(M,'feature4',{get:function(){return on(3);}});"
                + "Object.defineProperty(M,'feature5',{get:function(){return on(4);}});"
                + "Object.defineProperty(M,'ik',{get:function(){return on(4);}});"
                + "Object.defineProperty(M,'dmg',{get:function(){return val(1);}});"
                + "Object.defineProperty(M,'spd',{get:function(){return val(2);}});"
                + "G.MOD=M;})();";
    }

    private static String stateJs() {
        return "(function(){var G=(typeof globalThis!=='undefined')?globalThis:window;"
                + "var s=G.__starryLfdlState=G.__starryLfdlState||{};s.ret=s.ret||[];s.val=s.val||[];"
                + assignments() + "})();";
    }

    private static void pushState() {
        LfdlJsBridge.evalOnGLThread(stateJs());
    }

    private static boolean probeEngine() {
        File dir = LfdlJsBridge.getFilesDir();
        if (dir == null) return false;
        File ready = new File(dir, ".lfdl_ready");
        if (ready.exists()) ready.delete();
        String path = ready.getAbsolutePath().replace("\\", "\\\\").replace("'", "\\'");
        LfdlJsBridge.evalOnGLThread("try{jsb.fileUtils.writeStringToFile('1','" + path + "')}catch(e){}");
        long until = SystemClock.uptimeMillis() + 600L;
        while (SystemClock.uptimeMillis() < until) {
            if (ready.exists()) {
                ready.delete();
                return true;
            }
            SystemClock.sleep(20L);
        }
        return false;
    }

    private static void workerLoop() {
        boolean installed = false;
        int iter = 0;
        int replay = 0;
        while (true) {
            try {
                if (LfdlJsBridge.isCocosEvalSafe()) {
                    if (!installed) {
                        if (probeEngine()) {
                            String patch = nativePatchJs();
                            if (patch != null && !patch.isEmpty()) {
                                LfdlJsBridge.evalOnGLThread(bootJs());
                                LfdlJsBridge.evalOnGLThread(patch);
                                installed = true;
                                Log.i(TAG, "[Lfdl] engine ready at iter=" + iter);
                                Log.i(TAG, "[Lfdl] patch installed");
                            }
                        }
                    }
                    if (installed) {
                        pushState();
                        replay++;
                        if (replay % 3 == 0) {
                            String patch = nativePatchJs();
                            LfdlJsBridge.evalOnGLThread(bootJs());
                            if (patch != null) LfdlJsBridge.evalOnGLThread(patch);
                        }
                    }
                } else if (installed) {
                    installed = false;
                }
                iter++;
                Thread.sleep(installed ? 1500L : 150L);
            } catch (Throwable t) {
                Log.w(TAG, "[Lfdl] bridge loop: " + t);
                try { Thread.sleep(500L); } catch (InterruptedException ignored) { }
            }
        }
    }
}
