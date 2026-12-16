package com.starry.menu.host;

import android.app.Activity;
import android.graphics.Color;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.FrameLayout;

import com.starry.menu.model.MenuPreferenceKeys;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.draw.ViewBackdropSource;
import com.starry.menu.ui.view.FloatingOrbView;
import com.starry.menu.ui.view.MenuOverlayView;
import com.starry.menu.ui.view.StarlightBackdropView;
import com.starry.menu.ui.theme.StarTokens;

public final class MenuShellActivity extends Activity implements MenuOverlayView.Listener {
    private FrameLayout root;
    private StarlightBackdropView backdrop;
    private FloatingOrbView orb;
    private MenuOverlayView overlay;
    private LocalMenuHost host;
    private MenuController controller;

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
        boolean reduceMotion = controller.reduceMotion();
        backdrop.setMotionEnabled(!reduceMotion);
        orb.setMotionEnabled(!reduceMotion);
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
        orb.setVisibility(open ? View.GONE : View.VISIBLE);
        if (!open) orb.setMotionEnabled(!controller.reduceMotion());
    }

    @Override
    public void onMotionPreferenceChanged(boolean reduceMotion) {
        backdrop.setMotionEnabled(!reduceMotion);
        orb.setMotionEnabled(!reduceMotion);
    }

    @Override
    public void onBackPressed() {
        if (overlay != null && overlay.handleBack()) return;
        super.onBackPressed();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (controller != null) {
            controller.close();
            controller = null;
        }
    }
}
