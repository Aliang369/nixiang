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
import android.view.WindowManager;
import android.view.animation.DecelerateInterpolator;
import android.animation.ValueAnimator;
import android.widget.FrameLayout;

import com.starry.menu.host.guard.GuardRuntime;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.WorkshopContent;
import com.starry.menu.ui.draw.ViewBackdropSource;
import com.starry.menu.ui.view.FloatingOrbView;
import com.starry.menu.ui.view.MenuOverlayView;
import com.starry.menu.ui.view.StartupToastHost;

import java.util.List;

/** 跑跑卡丁车 定制2 私有悬浮宿主：主菜单球 + 创意工坊最多 3 个快捷球。 */
public final class Ppkdc2OverlayHost {
    private static final String TAG = "Ppkdc2Overlay";
    private static final float SHAKE_THRESHOLD = 2.0f * SensorManager.GRAVITY_EARTH;
    private static final String ORB_PREFS = "ppkdc2_orb";
    private static final String BALL_PREFS = "ppkdc2_shortcut_orb";
    private static final String KEY_ORB_SIDE = "side";
    private static final String KEY_ORB_Y = "y_ratio";
    private static final float[] DEFAULT_BALL_Y = { 0f, 0.34f, 0.46f, 0.58f };

    private static Application sApp;
    private static Context sMenuContext;
    private static LocalMenuHost sLocalHost;
    private static Ppkdc2MenuHost sHost;
    private static MenuController sController;
    private static Activity sActivity;
    private static FrameLayout sRoot;
    private static MenuOverlayView sOverlay;
    private static FloatingOrbView sOrb;
    private static StartupToastHost sToastHost;
    private static final Ppkdc2ShortcutBallView[] sBalls = new Ppkdc2ShortcutBallView[4];
    private static final boolean[] sBallDragging = new boolean[4];
    private static SensorManager sSensorManager;
    private static Sensor sAccelerometer;
    private static boolean sSensorRegistered;
    private static SensorEventListener sShakeListener;
    private static boolean sHidden;
    private static boolean sClosed;
    private static boolean sOrbDragging;
    private static boolean sOverlayOpen;
    private static ValueAnimator sOrbSnapAnim;
    private static int sInsetLeft, sInsetTop, sInsetRight, sInsetBottom;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    private Ppkdc2OverlayHost() { }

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
        sHost = new Ppkdc2MenuHost(sLocalHost, menuContext);
        sController = new MenuController(menuContext, sHost);
        WorkshopContent.install(new WorkshopContent.Provider() {
            @Override public View create(Context ctx) {
                return new Ppkdc2WorkshopView(ctx, sHost);
            }
        });
        sHost.addShortcutListener(new Runnable() {
            @Override public void run() {
                if (Looper.myLooper() == Looper.getMainLooper()) refreshBalls();
                else MAIN.post(new Runnable() { @Override public void run() { refreshBalls(); } });
            }
        });
        final Runnable hookInit = new Runnable() {
            int attempts = 0;
            @Override public void run() {
                if (sClosed) return;
                boolean ok = callInstallHooks();
                if (!ok) MAIN.postDelayed(this, attempts++ < 20 ? 2000L : 5000L);
            }
        };
        MAIN.postDelayed(hookInit, 8000L);
        sLocalHost.setStartupToastListener(new LocalMenuHost.StartupToastListener() {
            @Override public void onStartupToasts(final List<String> toasts) {
                if (toasts == null || toasts.isEmpty()) return;
                MAIN.post(new Runnable() {
                    @Override public void run() {
                        for (int i = 0; i < toasts.size(); i++) {
                            final String text = toasts.get(i);
                            MAIN.postDelayed(new Runnable() {
                                @Override public void run() {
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
            @Override public void onActivityResumed(Activity activity) { maybeAttach(activity); }
            @Override public void onActivityPaused(Activity activity) { }
            @Override public void onActivityStopped(Activity activity) { }
            @Override public void onActivitySaveInstanceState(Activity activity, Bundle outState) { }
            @Override public void onActivityDestroyed(Activity activity) { detachIf(activity); }
        });
        Log.i(TAG, "overlay host initialized");
    }


    private static boolean callInstallHooks() {
        try {
            Class<?> cls = Class.forName("com.starry.magic.ppkdc2.Ppkdc2Hooks");
            Object r = cls.getMethod("install").invoke(null);
            return Boolean.TRUE.equals(r);
        } catch (Throwable t) {
            Log.w(TAG, "install hooks failed: " + t);
            return false;
        }
    }

    private static boolean isGameActivity(Activity activity) {
        if (activity == null) return false;
        String n = activity.getClass().getName();
        return n.startsWith("com.unity3d.player.") || n.contains("WePopActivity") || n.contains("UnityPlayerActivity");
    }

    private static void enableHwAccel(Activity activity) {
        if (!isGameActivity(activity)) return;
        try {
            android.view.Window w = activity.getWindow();
            if (w == null) return;
            if ((w.getAttributes().flags & WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED) == 0) {
                w.addFlags(WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED);
                Log.i(TAG, "hw accel enabled on " + activity.getClass().getSimpleName());
            }
        } catch (Throwable t) { Log.w(TAG, "enableHwAccel failed: " + t); }
    }

    private static void maybeAttach(Activity activity) {
        if (sClosed || activity == null || activity.isFinishing() || activity.isDestroyed()) return;
        if (!isGameActivity(activity)) return;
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
        sRoot = null; sOverlay = null; sOrb = null; sToastHost = null; sOverlayOpen = false;
        for (int i = 1; i <= 3; i++) { sBalls[i] = null; sBallDragging[i] = false; }
    }

    private static int dp(float v) { return Math.round(v * sMenuContext.getResources().getDisplayMetrics().density); }

    private static void attach(final Activity activity) {
        if (sController == null) return;
        try {
            final FrameLayout root = new FrameLayout(sMenuContext);
            root.setClickable(false);
            root.setFocusable(false);
            final MenuOverlayView overlay = new MenuOverlayView(sMenuContext);
            final FloatingOrbView orb = new FloatingOrbView(sMenuContext);
            final StartupToastHost toastHost = new StartupToastHost(sMenuContext);
            root.addView(orb, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.LEFT));
            for (int i = 1; i <= 3; i++) {
                final int idx = i;
                Ppkdc2ShortcutBallView ball = new Ppkdc2ShortcutBallView(sMenuContext, idx);
                ball.setVisibility(View.GONE);
                ball.setListener(new Ppkdc2ShortcutBallView.Listener() {
                    @Override public void onBallClick(int index) {
                        Log.i(TAG, "shortcut ball clicked " + index);
                        if (sHost != null) sHost.toggleShortcut(index);
                    }
                    @Override public void onBallDragStart(int index) { sBallDragging[index] = true; }
                    @Override public void onBallDragTo(int index, float left, float top) {
                        Ppkdc2ShortcutBallView b = sBalls[index];
                        int[] bounds = ballBounds(index);
                        if (b == null || bounds == null) return;
                        b.setX(clamp(Math.round(left), bounds[0], bounds[1]));
                        b.setY(clamp(Math.round(top), bounds[2], bounds[3]));
                    }
                    @Override public void onBallDragEnd(int index) { finishBallDrag(index); }
                });
                root.addView(ball, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.LEFT));
                sBalls[i] = ball;
            }
            root.addView(overlay, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
            root.addView(toastHost, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
            sRoot = root; sOverlay = overlay; sOrb = orb; sToastHost = toastHost; sOverlayOpen = false;
            final View backdropView = activity.findViewById(android.R.id.content);
            overlay.bind(sController, new ViewBackdropSource(backdropView), new MenuOverlayView.Listener() {
                @Override public void onOpenChanged(boolean open) {
                    sOverlayOpen = open;
                    if (sOrb != null) sOrb.setVisibility(open || sHidden ? View.GONE : View.VISIBLE);
                    refreshBalls();
                }
                @Override public void onHideRequested() {
                    sHidden = true;
                    if (sOverlay != null) sOverlay.close(false);
                    if (sOrb != null) sOrb.setVisibility(View.GONE);
                    // 隐藏菜单只隐藏主菜单球与面板；创意工坊快捷悬浮球保持显示，不随 sRoot 一起隐藏。
                    refreshBalls();
                    registerShake();
                }
                @Override public void onExitRequested() { exitMenu(); }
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
                    root.post(new Runnable() { @Override public void run() { applyOrbAnchor(); applyAllBallAnchors(); } });
                    return insets;
                }
            });
            root.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
                @Override public void onLayoutChange(View v, int l, int t, int r, int b, int ol, int ot, int or, int ob) {
                    if (r - l != or - ol || b - t != ob - ot) { applyOrbAnchor(); applyAllBallAnchors(); }
                }
            });
            ViewGroup decor = (ViewGroup) activity.getWindow().getDecorView();
            decor.addView(root, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
            root.requestApplyInsets();
            WindowInsets insets = decor.getRootWindowInsets();
            if (insets != null) overlay.applyInsets(insets);
            root.post(new Runnable() { @Override public void run() { applyOrbAnchor(); applyAllBallAnchors(); refreshBalls(); } });
            Log.i(TAG, "attached to " + activity.getClass().getName());
        } catch (Throwable t) { Log.e(TAG, "attach failed", t); }
    }

    private static void refreshBalls() {
        if (sHost == null) return;
        // 隐藏菜单（sHidden）不隐藏快捷悬浮球；只受退出（sClosed）与面板打开（sOverlayOpen）控制。
        boolean baseVisible = !sClosed && !sOverlayOpen;
        boolean featureOk = sHost.isShortcutFeatureAvailable();
        for (int i = 1; i <= 3; i++) {
            Ppkdc2ShortcutBallView b = sBalls[i];
            if (b == null) continue;
            boolean show = baseVisible && featureOk && sHost.isShortcutShown(i);
            b.setVisibility(show ? View.VISIBLE : View.GONE);
            b.setActiveState(sHost.activeShortcut() == i);
            if (show && !sBallDragging[i]) applyBallAnchor(i);
        }
    }

    private static int[] ballBounds(int idx) {
        if (sRoot == null || sBalls[idx] == null) return null;
        int width = sRoot.getWidth(), height = sRoot.getHeight();
        int w = sBalls[idx].getWidth() > 0 ? sBalls[idx].getWidth() : dp(56f);
        int h = sBalls[idx].getHeight() > 0 ? sBalls[idx].getHeight() : w;
        if (width <= 0 || height <= 0) return null;
        int minX = sInsetLeft + dp(12f);
        int maxX = Math.max(minX, width - sInsetRight - w - dp(12f));
        int minY = sInsetTop + dp(16f);
        int maxY = Math.max(minY, height - sInsetBottom - h - dp(24f));
        return new int[] { minX, maxX, minY, maxY };
    }

    private static void applyBallAnchor(int idx) {
        Ppkdc2ShortcutBallView b = sBalls[idx];
        int[] bounds = ballBounds(idx);
        if (b == null || bounds == null) return;
        SharedPreferences prefs = sMenuContext.getSharedPreferences(BALL_PREFS, Context.MODE_PRIVATE);
        boolean left = !"R".equals(prefs.getString("side_" + idx, "L"));
        float ratio = prefs.getFloat("y_" + idx, DEFAULT_BALL_Y[idx]);
        if (ratio < 0f) ratio = 0f; if (ratio > 1f) ratio = 1f;
        int x = left ? bounds[0] : bounds[1];
        int y = bounds[2] + Math.round(ratio * (bounds[3] - bounds[2]));
        b.setX(x); b.setY(y);
    }

    private static void applyAllBallAnchors() {
        for (int i = 1; i <= 3; i++) if (!sBallDragging[i]) applyBallAnchor(i);
    }

    private static void finishBallDrag(int idx) {
        sBallDragging[idx] = false;
        Ppkdc2ShortcutBallView b = sBalls[idx];
        int[] bounds = ballBounds(idx);
        if (b == null || bounds == null) return;
        float x = b.getX(), y = b.getY();
        boolean left = (x - bounds[0]) <= (bounds[1] - x);
        float ratio = bounds[3] > bounds[2] ? (y - bounds[2]) / (float) (bounds[3] - bounds[2]) : 0f;
        if (ratio < 0f) ratio = 0f; if (ratio > 1f) ratio = 1f;
        sMenuContext.getSharedPreferences(BALL_PREFS, Context.MODE_PRIVATE).edit()
                .putString("side_" + idx, left ? "L" : "R").putFloat("y_" + idx, ratio).apply();
        applyBallAnchor(idx);
    }

    private static void exitMenu() {
        sClosed = true; sHidden = true;
        unregisterShake();
        if (sOverlay != null) sOverlay.close(false);
        detachCurrent();
        if (sController != null) { sController.close(); sController = null; }
        sHost = null; sLocalHost = null;
        Log.i(TAG, "menu exited without killing game process");
    }

    private static int clamp(int value, int min, int max) { return Math.max(min, Math.min(value, max)); }

    private static int[] orbBounds() {
        if (sRoot == null || sOrb == null) return null;
        int width = sRoot.getWidth(), height = sRoot.getHeight();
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
        lp.gravity = Gravity.TOP | Gravity.LEFT; lp.leftMargin = left; lp.topMargin = top;
        sOrb.setLayoutParams(lp);
    }

    private static void applyOrbAnchor() {
        if (sOrbDragging || sRoot == null || sOrb == null) return;
        int[] b = orbBounds(); if (b == null) return;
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
        int[] b = orbBounds(); if (lp == null || b == null) return;
        boolean left = (lp.leftMargin - b[0]) <= (b[1] - lp.leftMargin);
        float ratio = b[3] > b[2] ? (lp.topMargin - b[2]) / (float) (b[3] - b[2]) : 0f;
        ratio = Math.max(0f, Math.min(1f, ratio));
        sMenuContext.getSharedPreferences(ORB_PREFS, Context.MODE_PRIVATE).edit()
                .putString(KEY_ORB_SIDE, left ? "L" : "R").putFloat(KEY_ORB_Y, ratio).apply();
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
        sHidden = false; unregisterShake();
        if (sRoot != null) sRoot.setVisibility(View.VISIBLE);
        if (sOrb != null) sOrb.setVisibility(View.VISIBLE);
        if (sOverlay != null) sOverlay.open(true);
        refreshBalls();
    }
}
