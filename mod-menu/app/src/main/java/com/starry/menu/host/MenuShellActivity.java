package com.starry.menu.host;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.os.Process;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.FrameLayout;

import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.draw.ViewBackdropSource;
import com.starry.menu.ui.view.FloatingOrbView;
import com.starry.menu.ui.view.MenuOverlayView;
import com.starry.menu.ui.view.StarlightBackdropView;
import com.starry.menu.ui.theme.StarTokens;

public final class MenuShellActivity extends Activity implements MenuOverlayView.Listener, SensorEventListener {
    /** Accelerometer magnitude (about 2g) treated as a deliberate shake. */
    private static final float SHAKE_THRESHOLD = 2.0f * SensorManager.GRAVITY_EARTH;

    private FrameLayout root;
    private StarlightBackdropView backdrop;
    private FloatingOrbView orb;
    private MenuOverlayView overlay;
    private LocalMenuHost host;
    private MenuController controller;
    private SensorManager sensorManager;
    private Sensor accelerometer;
    private boolean sensorRegistered;
    private boolean hidden;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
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
                Gravity.BOTTOM | Gravity.END);
        orbLp.rightMargin = dp(14f);
        orbLp.bottomMargin = dp(16f);
        root.addView(orb, orbLp);

        overlay = new MenuOverlayView(this);
        root.addView(overlay, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        host = new LocalMenuHost(this);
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
                overlay.open(true);
            }
        });

        root.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                overlay.applyInsets(insets);
                FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) orb.getLayoutParams();
                int bottom = dp(16f) + insets.getSystemWindowInsetBottom();
                if (lp.bottomMargin != bottom) {
                    lp.bottomMargin = bottom;
                    orb.setLayoutParams(lp);
                }
                return insets;
            }
        });

        setContentView(root);
        root.requestApplyInsets();
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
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
        unregisterShakeListener();
        if (controller != null) {
            controller.close();
            controller = null;
        }
    }
}
