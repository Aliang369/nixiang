package com.starry.menu.host;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.content.SharedPreferences;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.animation.DecelerateInterpolator;
import android.animation.ValueAnimator;
import android.widget.FrameLayout;

import com.starry.menu.host.guard.GuardRuntime;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.draw.ViewBackdropSource;
import com.starry.menu.ui.view.FloatingOrbView;
import com.starry.menu.ui.view.MenuOverlayView;
import com.starry.menu.ui.view.StartupToastHost;

import java.util.ArrayList;
import java.util.List;

/** 寄宿游戏进程的悬浮球/菜单宿主：不新增 Activity，不杀游戏进程。 */
public final class Nhsy2OverlayHost {
    private static final String TAG = "Nhsy2Overlay";
    private static final float SHAKE_THRESHOLD = 2.0f * SensorManager.GRAVITY_EARTH;
    private static final String ORB_PREFS = "nhsy2_orb";
    private static final String KEY_ORB_SIDE = "side";
    private static final String KEY_ORB_Y = "y_ratio";

    private static Application sApp;
    private static Context sMenuContext;
    private static LocalMenuHost sLocalHost;
    private static Nhsy2MenuHost sHost;
    private static MenuController sController;
    private static Activity sActivity;
    private static FrameLayout sRoot;
    private static MenuOverlayView sOverlay;
    private static FloatingOrbView sOrb;
    private static StartupToastHost sToastHost;
    private static SensorManager sSensorManager;
    private static Sensor sAccelerometer;
    private static boolean sSensorRegistered;
    private static SensorEventListener sShakeListener;
    private static boolean sHidden;
    private static boolean sClosed;
    private static boolean sOrbDragging;
    private static ValueAnimator sOrbSnapAnim;
    private static int sInsetLeft, sInsetTop, sInsetRight, sInsetBottom;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    private Nhsy2OverlayHost() {
    }

    public static void init(Application app, Context menuContext) {
        if (sApp != null) return;
        sApp = app;
        sMenuContext = menuContext;
        try {
            GuardRuntime.init(app);
            Log.i(TAG, "guard available=" + GuardRuntime.isAvailable()
                    + " core=" + GuardRuntime.coreBuildId()
                    + " hostCert=" + GuardRuntime.hostCertSha256());
        } catch (Throwable t) {
            Log.w(TAG, "guard init failed: " + t);
        }
        sLocalHost = new LocalMenuHost(menuContext);
        sHost = new Nhsy2MenuHost(sLocalHost);
        sController = new MenuController(menuContext, sHost);
        sLocalHost.setStartupToastListener(new LocalMenuHost.StartupToastListener() {
            @Override
            public void onStartupToasts(final List<String> toasts) {
                if (toasts == null || toasts.isEmpty()) return;
                MAIN.post(new Runnable() {
                    @Override
                    public void run() {
                        for (int i = 0; i < toasts.size(); i++) {
                            final String text = toasts.get(i);
                            MAIN.postDelayed(new Runnable() {
                                @Override
                                public void run() {
                                    if (!sClosed && sToastHost != null) sToastHost.show(text);
                                }
                            }, i * 3000L);
                        }
                    }
                });
            }
        });
        sSensorManager = (SensorManager) app.getSystemService(Context.SENSOR_SERVICE);
        sAccelerometer = sSensorManager == null ? null : sSensorManager.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        app.registerActivityLifecycleCallbacks(new Application.ActivityLifecycleCallbacks() {
            @Override public void onActivityCreated(Activity activity, Bundle savedInstanceState) { enableHwAccel(activity); }
            @Override public void onActivityStarted(Activity activity) { enableHwAccel(activity); }
            @Override public void onActivityResumed(Activity activity) { enableHwAccel(activity); maybeAttach(activity); }
            @Override public void onActivityPaused(Activity activity) { }
            @Override public void onActivityStopped(Activity activity) { }
            @Override public void onActivitySaveInstanceState(Activity activity, Bundle outState) { }
            @Override public void onActivityDestroyed(Activity activity) { detachIf(activity); }
        });
        Log.i(TAG, "overlay host initialized");
    }

    /**
     * 菜单已在 Nhsy2InitProvider 阶段完成 Guard 校验并初始化；进程内首个 resume 的 Activity
     * （含 SplashActivity/Agreement/权限页）即可挂载悬浮球，不得只等游戏主 Activity 类名。
     */
    private static boolean isAttachableActivity(Activity activity) {
        return activity != null && !activity.isFinishing() && !activity.isDestroyed();
    }

    /** 官方 CustomAndroidActivity 在清单里写 hardwareAccelerated=false，窗口软件渲染会让挂在 DecorView 的
     *  自绘菜单每帧在主线程 CPU 光栅化（圣翼传说同款卡顿根因）。在窗口 addView 前补 FLAG_HARDWARE_ACCELERATED。 */
    private static void enableHwAccel(Activity activity) {
        if (activity == null) return;
        try {
            android.view.Window w = activity.getWindow();
            if (w == null) return;
            if ((w.getAttributes().flags & android.view.WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED) == 0) {
                w.addFlags(android.view.WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED);
                boolean appHw = (activity.getApplicationInfo().flags
                        & android.content.pm.ApplicationInfo.FLAG_HARDWARE_ACCELERATED) != 0;
                Log.i(TAG, "hw accel flag set on " + activity.getClass().getSimpleName() + " appHw=" + appHw);
            }
        } catch (Throwable t) {
            Log.w(TAG, "hw accel flag failed: " + t);
        }
    }

    private static void maybeAttach(Activity activity) {
        if (sClosed || !isAttachableActivity(activity)) return;
        if (sActivity == activity && sRoot != null && sRoot.getParent() != null) return;
        detachCurrent();
        sActivity = activity;
        sHidden = false;
        attach(activity);
    }

    private static void detachIf(Activity activity) {
        if (activity != null && activity == sActivity) {
            detachCurrent();
            sActivity = null;
        }
    }

    private static void detachCurrent() {
        unregisterShake();
        if (sRoot != null && sRoot.getParent() instanceof ViewGroup) {
            ((ViewGroup) sRoot.getParent()).removeView(sRoot);
        }
        sRoot = null;
        sOverlay = null;
        sOrb = null;
        sToastHost = null;
    }

    private static int dp(float v) {
        return Math.round(v * sMenuContext.getResources().getDisplayMetrics().density);
    }

    private static void attach(final Activity activity) {
        if (sController == null) return;
        try {
            final FrameLayout root = new FrameLayout(sMenuContext);
            root.setClickable(false);
            root.setFocusable(false);
            final MenuOverlayView overlay = new MenuOverlayView(sMenuContext);
            final FloatingOrbView orb = new FloatingOrbView(sMenuContext);
            final StartupToastHost toastHost = new StartupToastHost(sMenuContext);
            root.addView(orb, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                    Gravity.TOP | Gravity.LEFT));
            root.addView(overlay, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
            root.addView(toastHost, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
            sRoot = root;
            sOverlay = overlay;
            sOrb = orb;
            sToastHost = toastHost;
            final View backdropView = activity.findViewById(android.R.id.content);
            overlay.bind(sController, new ViewBackdropSource(backdropView), new MenuOverlayView.Listener() {
                @Override public void onOpenChanged(boolean open) {
                    if (sOrb != null) sOrb.setVisibility(open || sHidden ? View.GONE : View.VISIBLE);
                }
                @Override public void onHideRequested() {
                    sHidden = true;
                    if (sOverlay != null) sOverlay.close(false);
                    if (sOrb != null) sOrb.setVisibility(View.GONE);
                    if (sRoot != null) sRoot.setVisibility(View.GONE);
                    registerShake();
                }
                @Override public void onExitRequested() {
                    exitMenu();
                }
            });
            orb.setMotionEnabled(true);
            orb.setListener(new FloatingOrbView.Listener() {
                @Override public void onOrbClick() {
                    Log.i(TAG, "orb clicked");
                    if (sLocalHost != null) sLocalHost.refreshNativeMenuEntitlement();
                    if (sOverlay != null) sOverlay.open(true);
                }
                @Override public void onOrbDragStart() {
                    sOrbDragging = true;
                    if (sOrbSnapAnim != null) { sOrbSnapAnim.cancel(); sOrbSnapAnim = null; }
                }
                @Override public void onOrbDragTo(float left, float top) {
                    int[] b = orbBounds();
                    if (b == null) return;
                    setOrbLeftTop(clamp(Math.round(left), b[0], b[1]), clamp(Math.round(top), b[2], b[3]));
                }
                @Override public void onOrbDragEnd() { finishOrbDrag(); }
            });
            root.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
                @Override public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                    if (sOverlay != null) sOverlay.applyInsets(insets);
                    sInsetLeft = insets.getSystemWindowInsetLeft();
                    sInsetTop = insets.getSystemWindowInsetTop();
                    sInsetRight = insets.getSystemWindowInsetRight();
                    sInsetBottom = insets.getSystemWindowInsetBottom();
                    if (sToastHost != null) sToastHost.setSafeBottom(sInsetBottom);
                    root.post(new Runnable() { @Override public void run() { applyOrbAnchor(); } });
                    return insets;
                }
            });
            root.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
                @Override public void onLayoutChange(View v, int l, int t, int r, int b, int ol, int ot, int or, int ob) {
                    if (r - l != or - ol || b - t != ob - ot) applyOrbAnchor();
                }
            });
            ViewGroup decor = (ViewGroup) activity.getWindow().getDecorView();
            decor.addView(root, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
            root.requestApplyInsets();
            WindowInsets insets = decor.getRootWindowInsets();
            if (insets != null) overlay.applyInsets(insets);
            root.post(new Runnable() { @Override public void run() { applyOrbAnchor(); } });
            root.postDelayed(new Runnable() {
                @Override public void run() {
                    Log.i(TAG, "layout root=" + root.getWidth() + "x" + root.getHeight()
                            + " orb=" + orb.getLeft() + "," + orb.getTop()
                            + " orbVis=" + orb.getVisibility()
                            + " parent=" + (root.getParent() != null));
                }
            }, 1000L);
            Log.i(TAG, "attached to " + activity.getClass().getName());
        } catch (Throwable t) {
            Log.e(TAG, "attach failed", t);
        }
    }

    private static void exitMenu() {
        sClosed = true;
        sHidden = true;
        unregisterShake();
        if (sOverlay != null) sOverlay.close(false);
        detachCurrent();
        if (sController != null) {
            sController.close();
            sController = null;
        }
        sHost = null;
        sLocalHost = null;
        Log.i(TAG, "menu exited without killing game process");
    }

    private static int clamp(int value, int min, int max) {
        return Math.max(min, Math.min(value, max));
    }

    private static int[] orbBounds() {
        if (sRoot == null || sOrb == null) return null;
        int width = sRoot.getWidth();
        int height = sRoot.getHeight();
        int w = sOrb.getWidth() > 0 ? sOrb.getWidth() : dp(72f);
        int h = sOrb.getHeight() > 0 ? sOrb.getHeight() : w;
        if (width <= 0 || height <= 0) return null;
        int minX = sInsetLeft + dp(14f);
        int maxX = Math.max(minX, width - sInsetRight - w - dp(14f));
        int minY = sInsetTop + dp(10f);
        int maxY = Math.max(minY, height - sInsetBottom - h - dp(16f));
        return new int[] { minX, maxX, minY, maxY };
    }

    private static void setOrbLeftTop(int left, int top) {
        if (sOrb == null) return;
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) sOrb.getLayoutParams();
        if (lp == null) return;
        if (lp.gravity == (Gravity.TOP | Gravity.LEFT) && lp.leftMargin == left && lp.topMargin == top) return;
        lp.gravity = Gravity.TOP | Gravity.LEFT;
        lp.leftMargin = left;
        lp.topMargin = top;
        sOrb.setLayoutParams(lp);
    }

    private static void applyOrbAnchor() {
        if (sOrbDragging || sRoot == null || sOrb == null) return;
        int[] b = orbBounds();
        if (b == null) return;
        SharedPreferences prefs = sMenuContext.getSharedPreferences(ORB_PREFS, Context.MODE_PRIVATE);
        boolean left = "L".equals(prefs.getString(KEY_ORB_SIDE, "L"));
        float ratio = Math.max(0f, Math.min(1f, prefs.getFloat(KEY_ORB_Y, 1f / 3f)));
        int x = left ? b[0] : b[1];
        int y = b[2] + Math.round(ratio * (b[3] - b[2]));
        setOrbLeftTop(x, y);
    }

    private static void finishOrbDrag() {
        sOrbDragging = false;
        if (sOrb == null) return;
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) sOrb.getLayoutParams();
        int[] b = orbBounds();
        if (lp == null || b == null) return;
        boolean left = (lp.leftMargin - b[0]) <= (b[1] - lp.leftMargin);
        float ratio = b[3] > b[2] ? (lp.topMargin - b[2]) / (float) (b[3] - b[2]) : 0f;
        ratio = Math.max(0f, Math.min(1f, ratio));
        sMenuContext.getSharedPreferences(ORB_PREFS, Context.MODE_PRIVATE).edit()
                .putString(KEY_ORB_SIDE, left ? "L" : "R")
                .putFloat(KEY_ORB_Y, ratio).apply();
        final int targetX = left ? b[0] : b[1];
        final int top = lp.topMargin;
        if (lp.leftMargin == targetX) { setOrbLeftTop(targetX, top); return; }
        final int fromX = lp.leftMargin;
        if (sOrbSnapAnim != null) sOrbSnapAnim.cancel();
        sOrbSnapAnim = ValueAnimator.ofInt(fromX, targetX);
        sOrbSnapAnim.setDuration(180L);
        sOrbSnapAnim.setInterpolator(new DecelerateInterpolator());
        sOrbSnapAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override public void onAnimationUpdate(ValueAnimator animation) {
                setOrbLeftTop((Integer) animation.getAnimatedValue(), top);
            }
        });
        sOrbSnapAnim.start();
    }

    private static void registerShake() {
        if (sSensorRegistered || sSensorManager == null || sAccelerometer == null) return;
        if (sShakeListener == null) {
            sShakeListener = new SensorEventListener() {
                @Override public void onSensorChanged(SensorEvent event) {
                    if (!sHidden || sClosed) return;
                    float x = event.values[0], y = event.values[1], z = event.values[2];
                    double m = Math.sqrt((double) x * x + (double) y * y + (double) z * z);
                    if (m >= SHAKE_THRESHOLD) restoreMenu();
                }
                @Override public void onAccuracyChanged(Sensor sensor, int accuracy) { }
            };
        }
        sSensorRegistered = sSensorManager.registerListener(sShakeListener, sAccelerometer, SensorManager.SENSOR_DELAY_UI);
    }

    private static void unregisterShake() {
        if (!sSensorRegistered || sSensorManager == null) return;
        if (sShakeListener != null) sSensorManager.unregisterListener(sShakeListener);
        sSensorRegistered = false;
    }

    private static void restoreMenu() {
        if (!sHidden || sClosed) return;
        sHidden = false;
        unregisterShake();
        if (sRoot != null) sRoot.setVisibility(View.VISIBLE);
        if (sOrb != null) sOrb.setVisibility(View.VISIBLE);
        if (sOverlay != null) sOverlay.open(true);
    }
}
