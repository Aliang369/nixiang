package com.starry.menu.host;

import android.animation.ValueAnimator;
import android.app.Activity;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.animation.DecelerateInterpolator;
import android.widget.FrameLayout;

import java.util.ArrayList;
import java.util.List;

import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.draw.ViewBackdropSource;
import com.starry.menu.ui.view.FloatingOrbView;
import com.starry.menu.ui.view.MenuOverlayView;
import com.starry.menu.ui.view.StartupToastHost;
import com.starry.menu.ui.view.StarlightBackdropView;
import com.starry.menu.ui.theme.StarTokens;

public final class MenuShellActivity extends Activity implements MenuOverlayView.Listener, SensorEventListener {
    /** Accelerometer magnitude (about 2g) treated as a deliberate shake. */
    private static final float SHAKE_THRESHOLD = 2.0f * SensorManager.GRAVITY_EARTH;
    private static final String ORB_PREFS = "starlight_orb";
    private static final String KEY_ORB_SIDE = "side";
    private static final String KEY_ORB_Y = "y_ratio";

    private FrameLayout root;
    private StarlightBackdropView backdrop;
    private FloatingOrbView orb;
    private MenuOverlayView overlay;
    private StartupToastHost startupToastHost;
    private LocalMenuHost host;
    private MenuController controller;
    private SensorManager sensorManager;
    private Sensor accelerometer;
    private boolean sensorRegistered;
    private boolean hidden;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final List<String> pendingStartupToasts = new ArrayList<String>();
    private boolean startupToastsPlayed;
    private int insetLeft, insetTop, insetRight, insetBottom;
    private boolean orbDragging;
    private ValueAnimator orbSnapAnim;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        com.starry.menu.host.guard.GuardRuntime.init(this);
        getWindow().setStatusBarColor(Color.TRANSPARENT);
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);

        root = new FrameLayout(this);
        root.setBackgroundColor(StarTokens.BG_DEEP);

        backdrop = new StarlightBackdropView(this);
        root.addView(backdrop, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        orb = new FloatingOrbView(this);
        FrameLayout.LayoutParams orbLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.LEFT);
        root.addView(orb, orbLp);

        overlay = new MenuOverlayView(this);
        root.addView(overlay, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        startupToastHost = new StartupToastHost(this);
        root.addView(startupToastHost, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        host = new LocalMenuHost(this);
        host.setStartupToastListener(new LocalMenuHost.StartupToastListener() {
            @Override
            public void onStartupToasts(List<String> toasts) {
                if (toasts == null || toasts.isEmpty()) return;
                pendingStartupToasts.clear();
                pendingStartupToasts.addAll(toasts);
                tryPlayStartupToasts();
            }
        });
        controller = new MenuController(this, host);
        overlay.bind(controller, new ViewBackdropSource(backdrop), this);
        overlay.setVisibility(View.GONE);
        backdrop.setMotionEnabled(true);
        orb.setMotionEnabled(true);
        sensorManager = (SensorManager) getSystemService(Context.SENSOR_SERVICE);
        accelerometer = sensorManager == null ? null : sensorManager.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        orb.setListener(new FloatingOrbView.Listener() {
            @Override
            public void onOrbClick() {
                if (host != null) host.refreshNativeMenuEntitlement();
                overlay.open(true);
            }

            @Override
            public void onOrbDragStart() {
                orbDragging = true;
                if (orbSnapAnim != null) {
                    orbSnapAnim.cancel();
                    orbSnapAnim = null;
                }
            }

            @Override
            public void onOrbDragTo(float left, float top) {
                int[] bounds = orbDragBounds();
                if (bounds == null) return;
                setOrbLeftTop(clamp(Math.round(left), bounds[0], bounds[1]),
                        clamp(Math.round(top), bounds[2], bounds[3]));
            }

            @Override
            public void onOrbDragEnd() {
                finishOrbDrag();
            }
        });

        root.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                overlay.applyInsets(insets);
                insetLeft = insets.getSystemWindowInsetLeft();
                insetTop = insets.getSystemWindowInsetTop();
                insetRight = insets.getSystemWindowInsetRight();
                insetBottom = insets.getSystemWindowInsetBottom();
                if (startupToastHost != null) startupToastHost.setSafeBottom(insetBottom);
                root.post(new Runnable() {
                    @Override
                    public void run() { applyOrbAnchor(); }
                });
                return insets;
            }
        });
        root.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
            @Override
            public void onLayoutChange(View v, int left, int top, int right, int bottom,
                                       int oldLeft, int oldTop, int oldRight, int oldBottom) {
                if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop) {
                    applyOrbAnchor();
                }
            }
        });

        setContentView(root);
        root.requestApplyInsets();
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private static int clamp(int value, int min, int max) {
        return Math.max(min, Math.min(value, max));
    }

    /** 悬浮球可拖范围 [minX, maxX, minY, maxY]，留出安全区与 14dp 左右 / 10dp 上 / 16dp 下边距。 */
    private int[] orbDragBounds() {
        if (root == null || orb == null) return null;
        int width = root.getWidth();
        int height = root.getHeight();
        // 转屏后旧左 margin 可能把球挤出父容器 -> onMeasure 得到 0 宽；用 72dp 设计尺寸兜底。
        int w = orb.getWidth();
        int h = orb.getHeight();
        if (w <= 0) w = dp(72f);
        if (h <= 0) h = w;
        if (width <= 0 || height <= 0) return null;
        int minX = insetLeft + dp(14f);
        int maxX = Math.max(minX, width - insetRight - w - dp(14f));
        int minY = insetTop + dp(10f);
        int maxY = Math.max(minY, height - insetBottom - h - dp(16f));
        return new int[] { minX, maxX, minY, maxY };
    }

    private void setOrbLeftTop(int left, int top) {
        if (orb == null) return;
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) orb.getLayoutParams();
        if (lp == null) return;
        int gravity = Gravity.TOP | Gravity.LEFT;
        if (lp.gravity == gravity && lp.leftMargin == left && lp.topMargin == top) return;
        lp.gravity = gravity;
        lp.leftMargin = left;
        lp.topMargin = top;
        orb.setLayoutParams(lp);
    }

    /** 恢复悬浮球位置：side=左/右，y_ratio=纵向可拖范围比例（0 顶、1 底）；默认左上角 1/3 处。 */
    private void applyOrbAnchor() {
        if (orbDragging) return;
        int[] bounds = orbDragBounds();
        if (bounds == null) return;
        if (orbSnapAnim != null) {
            orbSnapAnim.cancel();
            orbSnapAnim = null;
        }
        SharedPreferences prefs = getSharedPreferences(ORB_PREFS, MODE_PRIVATE);
        boolean left = "L".equals(prefs.getString(KEY_ORB_SIDE, "L"));
        float ratio = prefs.getFloat(KEY_ORB_Y, 1f / 3f);
        ratio = Math.max(0f, Math.min(1f, ratio));
        int x = left ? bounds[0] : bounds[1];
        int y = bounds[2] + Math.round(ratio * (bounds[3] - bounds[2]));
        setOrbLeftTop(x, y);
    }

    private void finishOrbDrag() {
        orbDragging = false;
        if (orb == null) return;
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) orb.getLayoutParams();
        int[] bounds = orbDragBounds();
        if (lp == null || bounds == null) return;
        boolean left = (lp.leftMargin - bounds[0]) <= (bounds[1] - lp.leftMargin);
        float ratio = bounds[3] > bounds[2]
                ? (lp.topMargin - bounds[2]) / (float) (bounds[3] - bounds[2]) : 0f;
        ratio = Math.max(0f, Math.min(1f, ratio));
        getSharedPreferences(ORB_PREFS, MODE_PRIVATE).edit()
                .putString(KEY_ORB_SIDE, left ? "L" : "R")
                .putFloat(KEY_ORB_Y, ratio)
                .apply();
        animateOrbTo(left ? bounds[0] : bounds[1], lp.topMargin);
    }

    /** 松手后 180ms 缓动吸附到最近的左/右边缘（纵向位置不变）。 */
    private void animateOrbTo(final int targetX, final int top) {
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) orb.getLayoutParams();
        if (lp == null) return;
        int fromX = lp.leftMargin;
        if (orbSnapAnim != null) orbSnapAnim.cancel();
        if (fromX == targetX) {
            setOrbLeftTop(targetX, top);
            return;
        }
        orbSnapAnim = ValueAnimator.ofInt(fromX, targetX);
        orbSnapAnim.setDuration(180L);
        orbSnapAnim.setInterpolator(new DecelerateInterpolator());
        orbSnapAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                setOrbLeftTop((Integer) animation.getAnimatedValue(), top);
            }
        });
        orbSnapAnim.start();
    }

    @Override
    public void onOpenChanged(boolean open) {
        if (!open) orb.setMotionEnabled(true);
        if (hidden) {
            orb.setVisibility(View.GONE);
            return;
        }
        orb.setVisibility(open ? View.GONE : View.VISIBLE);
    }

    /** 后台开屏 Toast：程序启动（数据到达）后按 sort_order 顺序播放（每条 3 秒），纯文字无图标。 */
    private void tryPlayStartupToasts() {
        if (startupToastsPlayed || pendingStartupToasts.isEmpty()) return;
        startupToastsPlayed = true;
        for (int i = 0; i < pendingStartupToasts.size(); i++) {
            final String message = pendingStartupToasts.get(i);
            mainHandler.postDelayed(new Runnable() {
                @Override
                public void run() {
                    if (!isFinishing() && startupToastHost != null) startupToastHost.show(message);
                }
            }, i * 3000L);
        }
    }

    @Override
    public void onHideRequested() {
        if (hidden) return;
        hidden = true;
        if (overlay != null) overlay.close(false);
        if (orb != null) orb.setVisibility(View.GONE);
        registerShakeListener();
    }

    @Override
    public void onExitRequested() {
        hidden = true;
        unregisterShakeListener();
        if (overlay != null) overlay.close(false);
        if (orb != null) orb.setVisibility(View.GONE);
        if (controller != null) {
            controller.close();
            controller = null;
        }
        finishAndRemoveTask();
        Process.killProcess(Process.myPid());
    }

    private void registerShakeListener() {
        if (sensorRegistered || sensorManager == null || accelerometer == null) return;
        sensorRegistered = sensorManager.registerListener(this, accelerometer, SensorManager.SENSOR_DELAY_UI);
    }

    private void unregisterShakeListener() {
        if (!sensorRegistered || sensorManager == null) return;
        sensorManager.unregisterListener(this);
        sensorRegistered = false;
    }

    private void restoreMenuFromShake() {
        if (!hidden) return;
        hidden = false;
        unregisterShakeListener();
        if (orb != null) orb.setVisibility(View.VISIBLE);
        if (overlay != null) overlay.open(true);
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        if (!hidden || event == null || event.sensor == null
                || event.sensor.getType() != Sensor.TYPE_ACCELEROMETER) return;
        float x = event.values[0];
        float y = event.values[1];
        float z = event.values[2];
        double magnitude = Math.sqrt((double) x * x + (double) y * y + (double) z * z);
        if (magnitude >= SHAKE_THRESHOLD) restoreMenuFromShake();
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) {
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (hidden) registerShakeListener();
    }

    @Override
    protected void onPause() {
        super.onPause();
        unregisterShakeListener();
    }

    @Override
    public void onBackPressed() {
        if (overlay != null && overlay.handleBack()) return;
        super.onBackPressed();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        mainHandler.removeCallbacksAndMessages(null);
        if (orbSnapAnim != null) { orbSnapAnim.cancel(); orbSnapAnim = null; }
        unregisterShakeListener();
        if (controller != null) {
            controller.close();
            controller = null;
        }
    }
}
