package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.MenuItem;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.BackdropSource;
import com.starry.menu.ui.theme.GlassTier;

public final class MenuOverlayView extends ViewGroup implements MenuController.Listener, FeatureCardView.Host {
    public interface Listener {
        void onOpenChanged(boolean open);
        void onMotionPreferenceChanged(boolean reduceMotion);
    }

    private final Context context;
    private final ScrimView scrim;
    private final MenuPanelView panel;
    private final ToastHost toastHost;
    private final ConfirmDialog confirmDialog;
    private final float density;
    private MenuController controller;
    private Listener listener;
    private boolean open;
    private boolean motionEnabled = true;
    private ValueAnimator scrimAnim;
    private final Runnable hideTask = new Runnable() {
        @Override
        public void run() {
            if (!open) setVisibility(GONE);
        }
    };

    public MenuOverlayView(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        setWillNotDraw(true);
        scrim = new ScrimView(context);
        scrim.setOnClickListener(new OnClickListener() {
            @Override
            public void onClick(View v) {
                close(true);
            }
        });
        panel = new MenuPanelView(context);
        toastHost = new ToastHost(context);
        confirmDialog = new ConfirmDialog(context);
        addView(scrim);
        addView(panel);
        addView(toastHost);
        addView(confirmDialog);
        setVisibility(GONE);
    }

    private float dp(float v) { return v * density; }

    public void bind(MenuController menuController, BackdropSource backdropSource, Listener overlayListener) {
        this.controller = menuController;
        this.listener = overlayListener;
        motionEnabled = !menuController.reduceMotion();
        panel.setBackdropSource(backdropSource);
        panel.setReduceMotion(!motionEnabled);
        panel.setTier(menuController.currentTier());
        panel.bind(menuController, this, new MenuPanelView.Listener() {
            @Override
            public void onCloseRequested() {
                close(true);
            }
        });
        toastHost.setMotionEnabled(motionEnabled);
        confirmDialog.setMotionEnabled(motionEnabled);
        scrim.setMotionEnabled(motionEnabled);
        menuController.setListener(this);
    }

    public boolean isOpen() { return open; }

    public void open(boolean animate) {
        if (open) return;
        removeCallbacks(hideTask);
        open = true;
        setVisibility(VISIBLE);
        if (!animate || !motionEnabled) {
            scrim.setAlpha(1f);
            panel.setOpen(true, false);
        } else {
            scrim.setAlpha(0f);
            if (scrimAnim != null) { scrimAnim.cancel(); scrimAnim = null; }
            scrimAnim = ValueAnimator.ofFloat(0f, 1f);
            scrimAnim.setDuration(320L);
            scrimAnim.setInterpolator(new DecelerateInterpolator(1.4f));
            scrimAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator animation) {
                    scrim.setAlpha((Float) animation.getAnimatedValue());
                }
            });
            scrimAnim.start();
            panel.setOpen(true, true);
        }
        if (listener != null) listener.onOpenChanged(true);
    }

    public void close(boolean animate) {
        if (!open) return;
        if (confirmDialog.isShowing()) confirmDialog.dismiss(false);
        open = false;
        removeCallbacks(hideTask);
        if (!animate || !motionEnabled) {
            scrim.setAlpha(0f);
            panel.setOpen(false, false);
            setVisibility(GONE);
        } else {
            if (scrimAnim != null) { scrimAnim.cancel(); scrimAnim = null; }
            scrimAnim = ValueAnimator.ofFloat(scrim.getAlpha(), 0f);
            scrimAnim.setDuration(280L);
            scrimAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator animation) {
                    scrim.setAlpha((Float) animation.getAnimatedValue());
                }
            });
            scrimAnim.start();
            panel.setOpen(false, true);
            postDelayed(hideTask, 300L);
        }
        if (listener != null) listener.onOpenChanged(false);
    }

    public boolean handleBack() {
        if (confirmDialog.handleBack()) return true;
        if (open) {
            close(true);
            return true;
        }
        return false;
    }

    @Override
    public WindowInsets onApplyWindowInsets(WindowInsets insets) {
        applyInsets(insets);
        return insets;
    }

    public void applyInsets(WindowInsets insets) {
        if (insets == null) return;
        int left = insets.getSystemWindowInsetLeft();
        int top = insets.getSystemWindowInsetTop();
        int right = insets.getSystemWindowInsetRight();
        int bottom = insets.getSystemWindowInsetBottom();
        panel.setSafeInsets(left, top, right, bottom);
        toastHost.setSafeBottom(bottom);
        confirmDialog.setSafeInsets(top, bottom);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        int exactW = MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY);
        int exactH = MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY);
        scrim.measure(exactW, exactH);
        panel.measure(exactW, exactH);
        toastHost.measure(exactW, exactH);
        confirmDialog.measure(exactW, exactH);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = getWidth();
        int height = getHeight();
        scrim.layout(0, 0, width, height);
        panel.layout(0, 0, width, height);
        toastHost.layout(0, 0, width, height);
        confirmDialog.layout(0, 0, width, height);
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        removeCallbacks(hideTask);
        if (scrimAnim != null) { scrimAnim.cancel(); scrimAnim = null; }
    }

    // MenuController.Listener
    @Override
    public void onMenuDataChanged() {
        panel.refreshAll();
    }

    @Override
    public void onItemStateChanged(String itemId) {
        panel.refreshCard(itemId);
    }

    @Override
    public void onNoticeChanged() {
        panel.refreshNotice();
    }

    @Override
    public void onPreferencesChanged(GlassTier tier, boolean reduceMotion) {
        motionEnabled = !reduceMotion;
        panel.setTier(tier);
        panel.setReduceMotion(reduceMotion);
        toastHost.setMotionEnabled(motionEnabled);
        confirmDialog.setMotionEnabled(motionEnabled);
        scrim.setMotionEnabled(motionEnabled);
        if (listener != null) listener.onMotionPreferenceChanged(reduceMotion);
    }

    @Override
    public void onToast(String message, MenuController.ToastTone tone) {
        toastHost.show(message, tone);
    }

    // FeatureCardView.Host
    @Override
    public void onCardAction(FeatureCardView card, MenuItem item) {
        if (controller == null) return;
        if (item.confirm() != null) {
            confirmDialog.show(item.confirm(),
                    context.getString(R.string.menu_confirm_default_title),
                    context.getString(R.string.menu_confirm_default_button),
                    new Runnable() {
                        @Override
                        public void run() {
                            controller.requestAction(item);
                        }
                    });
        } else {
            controller.requestAction(item);
        }
    }

    @Override
    public void onCardFocus(FeatureCardView card, MenuItem item, boolean focused) {
        if (focused) panel.ensureCardVisible(card);
    }

    private static final class ScrimView extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private boolean motionEnabled = true;

        ScrimView(Context context) {
            super(context);
            setClickable(true);
        }

        void setMotionEnabled(boolean value) {
            motionEnabled = value;
        }

        @Override
        protected void onDraw(Canvas canvas) {
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, getWidth(), getHeight(),
                    new int[] { 0x3808081C, 0x8C060716 }, null, Shader.TileMode.CLAMP));
            canvas.drawRect(0f, 0f, getWidth(), getHeight(), paint);
            paint.setShader(null);
        }
    }
}
