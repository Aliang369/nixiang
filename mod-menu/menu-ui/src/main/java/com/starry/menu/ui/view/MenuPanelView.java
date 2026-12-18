package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.LinearInterpolator;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.draw.BackdropSource;
import com.starry.menu.ui.draw.BlurEngine;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

/** Full menu panel: one frosted-glass surface cut by divider lines, with a continuous border. */
public final class MenuPanelView extends ViewGroup implements SidebarView.Listener, MenuMainView.Listener {
    public interface Listener {
        void onCloseRequested();
        void onTermsRequested();
    }

    private final Context context;
    private final float density;
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF panelRect = new RectF();
    private final Path clipPath = new Path();
    private final Matrix borderMatrix = new Matrix();
    private final SidebarView sidebar;
    private final MenuMainView main;
    private MenuController controller;
    private FeatureCardView.Host cardHost;
    private AccountPageView.Listener accountListener;
    private SettingsPageView.Listener settingsListener;
    private Listener listener;
    private MenuTab activeTab;
    private AccentPalette accent = AccentPalette.VIOLET;
    private static final int SURFACE_COLOR = 0xFF121431;
    private static final float SURFACE_ALPHA = 0.80f;
    private static final float BLUR_RADIUS_DP = 18f;
    private static final float BLUR_DOWNSCALE = 8f;
    private static final float HIGHLIGHT_SCALE = 1.0f;
    private boolean motionEnabled = true;
    private ValueAnimator openAnim;
    private ValueAnimator borderFlowAnim;
    private SweepGradient borderFlowShader;
    private int flowColor0;
    private int flowColor1;
    private int flowColor2;
    private int flowColor3;
    private int flowCenterX;
    private int flowCenterY;
    private float borderPhase = 0f;
    private boolean panelOpen = false;
    private float openT = 1f;
    private int panelRadiusPx;
    private int sidebarWidthPx;
    private BackdropSource backdropSource;
    private Bitmap blurBitmap;
    private int blurTargetW;
    private int blurTargetH;
    private boolean blurScheduled;
    private boolean attached;
    private final Runnable captureTask = new Runnable() {
        @Override
        public void run() {
            blurScheduled = false;
            captureBackdrop();
        }
    };

    public MenuPanelView(Context context) {
        super(context);
        this.context = context;
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        sidebar = new SidebarView(context);
        sidebar.setListener(this);
        main = new MenuMainView(context);
        main.setListener(this);
        addView(sidebar);
        addView(main);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1.5f));
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void setBackdropSource(BackdropSource value) {
        backdropSource = value;
        blurBitmap = null;
        scheduleBlurCapture();
    }


    public void bind(MenuController menuController, FeatureCardView.Host host, Listener panelListener,
                     AccountPageView.Listener pageListener, SettingsPageView.Listener settingsPageListener) {
        this.controller = menuController;
        this.cardHost = host;
        this.listener = panelListener;
        this.accountListener = pageListener;
        this.settingsListener = settingsPageListener;
        MenuManifest manifest = menuController.manifest();
        activeTab = manifest.tabs().isEmpty() ? null : manifest.tabs().get(0);
        for (int i = 0; i < manifest.tabs().size(); i++) {
            if (MenuTabIds.GAMEPLAY.equals(manifest.tabs().get(i).id())) {
                activeTab = manifest.tabs().get(i);
                break;
            }
        }
        if (activeTab != null) accent = AccentPalette.forKey(activeTab.accentKey());
        motionEnabled = true;
        AccountSnapshot account = menuController.account();
        sidebar.bind(manifest, activeTab == null ? "" : activeTab.id(),
                account == null ? "" : account.nickname(), motionEnabled);
        if (activeTab != null) {
            main.bind(menuController, activeTab, accent, motionEnabled, cardHost, accountListener, settingsListener);
        }
        requestLayout();
        invalidate();
    }

    public void refreshAll() {
        if (controller == null) return;
        AccountSnapshot account = controller.account();
        sidebar.setAccountTag(account == null ? "" : account.nickname());
        main.refresh();
        invalidate();
    }

    public void refreshCard(String itemId) {
        main.refreshCard(itemId);
    }

    public void refreshNotice() {
        main.refreshNotice();
        requestLayout();
        invalidate();
    }

    public void ensureCardVisible(FeatureCardView card) {
        main.ensureCardVisible(card);
    }

    public void setOpen(boolean open, boolean animate) {
        if (openAnim != null) { openAnim.cancel(); openAnim = null; }
        panelOpen = open;
        if (open) {
            setVisibility(VISIBLE);
            startBorderFlow();
        } else {
            stopBorderFlow();
        }
        if (!animate || !motionEnabled) {
            openT = open ? 1f : 0f;
            applyOpenTransform();
            if (!open) setVisibility(INVISIBLE);
            return;
        }
        openAnim = ValueAnimator.ofFloat(openT, open ? 1f : 0f);
        openAnim.setDuration(open ? 360L : 240L);
        openAnim.setInterpolator(new DecelerateInterpolator(1.6f));
        final boolean targetOpen = open;
        openAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                openT = (Float) animation.getAnimatedValue();
                applyOpenTransform();
            }
        });
        openAnim.start();
        if (!open) {
            postDelayed(new Runnable() {
                @Override
                public void run() {
                    if (!targetOpen && openT <= 0.001f) setVisibility(INVISIBLE);
                }
            }, 250L);
        }
    }

    private void applyOpenTransform() {
        float scale = 0.975f + 0.025f * openT;
        setScaleX(scale);
        setScaleY(scale);
        setTranslationY((1f - openT) * dp(16f));
        setAlpha(openT);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        attached = true;
        scheduleBlurCapture();
        if (panelOpen) startBorderFlow();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        attached = false;
        removeCallbacks(captureTask);
        if (openAnim != null) { openAnim.cancel(); openAnim = null; }
        stopBorderFlow();
    }

    @Override
    protected void onVisibilityChanged(View changedView, int visibility) {
        super.onVisibilityChanged(changedView, visibility);
        if (visibility == VISIBLE && panelOpen) startBorderFlow();
        else stopBorderFlow();
    }

    @Override
    protected void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        if (visibility == VISIBLE && panelOpen) startBorderFlow();
        else stopBorderFlow();
    }

    private void startBorderFlow() {
        if (!motionEnabled || !panelOpen || !attached || !isShown()) return;
        if (borderFlowAnim != null) return;
        borderFlowAnim = ValueAnimator.ofFloat(0f, 1f);
        borderFlowAnim.setDuration(12000L);
        borderFlowAnim.setRepeatCount(ValueAnimator.INFINITE);
        borderFlowAnim.setInterpolator(new LinearInterpolator());
        borderFlowAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                borderPhase = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        borderFlowAnim.start();
    }

    private void stopBorderFlow() {
        if (borderFlowAnim != null) {
            borderFlowAnim.cancel();
            borderFlowAnim = null;
        }
        borderPhase = 0f;
    }

    private void scheduleBlurCapture() {
        if (blurScheduled) return;
        blurScheduled = true;
        removeCallbacks(captureTask);
        post(captureTask);
    }

    private void captureBackdrop() {
        if (backdropSource == null || panelRect.width() < 2f || panelRect.height() < 2f) return;
        int tw = Math.max(8, Math.round(panelRect.width() / BLUR_DOWNSCALE));
        int th = Math.max(8, Math.round(panelRect.height() / BLUR_DOWNSCALE));
        Bitmap raw = backdropSource.capture(tw, th);
        if (raw == null) {
            blurBitmap = null;
            invalidate();
            return;
        }
        int radius = Math.max(1, Math.round(BLUR_RADIUS_DP / BLUR_DOWNSCALE * 1.5f));
        blurBitmap = BlurEngine.blur(raw, radius);
        blurTargetW = tw;
        blurTargetH = th;
        invalidate();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        // Fixed landscape design canvas: every device renders this exact layout and is scaled by the host.
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        boolean portrait = height > width;
        float side = dp(10f);
        float vInset = portrait ? dp(140f) : side;
        panelRect.set(side, vInset, width - side, height - vInset);
        int panelW = Math.round(panelRect.width());
        int panelH = Math.round(panelRect.height());
        panelRadiusPx = (int) dp(26f);
        sidebarWidthPx = (int) dp(portrait ? 142f : 152f);
        int mainW = Math.max(0, panelW - sidebarWidthPx);
        main.setPortrait(portrait);
        sidebar.measure(MeasureSpec.makeMeasureSpec(sidebarWidthPx, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(panelH, MeasureSpec.EXACTLY));
        main.measure(MeasureSpec.makeMeasureSpec(mainW, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(panelH, MeasureSpec.EXACTLY));
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int left = Math.round(panelRect.left);
        int top = Math.round(panelRect.top);
        int right = Math.round(panelRect.right);
        int bottom = Math.round(panelRect.bottom);
        sidebar.layout(left, top, left + sidebarWidthPx, bottom);
        main.layout(left + sidebarWidthPx, top, right, bottom);
        if (attached && (blurBitmap == null
                || blurTargetW != Math.max(8, Math.round(panelRect.width() / BLUR_DOWNSCALE))
                || blurTargetH != Math.max(8, Math.round(panelRect.height() / BLUR_DOWNSCALE)))) {
            scheduleBlurCapture();
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (panelRect.isEmpty()) return;
        int radius = panelRadiusPx;
        canvas.save();
        clipPath.reset();
        clipPath.addRoundRect(panelRect, radius, radius, Path.Direction.CW);
        canvas.clipPath(clipPath);
        if (blurBitmap != null && !blurBitmap.isRecycled()) {
            bitmapPaint.setAlpha(255);
            canvas.drawBitmap(blurBitmap, null, panelRect, bitmapPaint);
        }
        float alpha = SURFACE_ALPHA;
        fillPaint.setShader(null);
        fillPaint.setColor(StarTokens.alpha(SURFACE_COLOR, alpha));
        canvas.drawRect(panelRect, fillPaint);
        fillPaint.setAlpha(255);
        fillPaint.setShader(new LinearGradient(panelRect.left, panelRect.top, panelRect.right, panelRect.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.10f * HIGHLIGHT_SCALE),
                        StarTokens.alpha(accent.accent, 0.05f),
                        StarTokens.alpha(0xFF0A0B22, 0.18f) },
                new float[] { 0f, 0.42f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(panelRect, fillPaint);
        fillPaint.setShader(null);
        canvas.restore();
    }

    @Override
    protected void dispatchDraw(Canvas canvas) {
        if (panelRect.isEmpty()) {
            super.dispatchDraw(canvas);
            return;
        }
        int save = canvas.save();
        clipPath.reset();
        clipPath.addRoundRect(panelRect, panelRadiusPx, panelRadiusPx, Path.Direction.CW);
        canvas.clipPath(clipPath);
        super.dispatchDraw(canvas);
        canvas.restoreToCount(save);

        int accentColor = StarTokens.mix(StarTokens.BRAND, StarTokens.BRAND_PALE, 0.35f);
        StarPaint.drawGlow(canvas, panelRect, panelRadiusPx, accentColor,
                0.9f * Math.min(1.15f, HIGHLIGHT_SCALE), glowPaint);
        float inset = dp(0.75f);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1.5f));
        float borderAlpha = Math.min(1f, 0.62f * HIGHLIGHT_SCALE);
        if (motionEnabled && borderFlowAnim != null) {
            int bright = StarTokens.mix(accentColor, 0xFFFFFFFF, 0.42f);
            int cyan = StarTokens.mix(accentColor, StarTokens.AURORA_CYAN, 0.55f);
            int pink = StarTokens.mix(accentColor, StarTokens.AURORA_PINK, 0.38f);
            int c0 = StarTokens.alpha(accentColor, borderAlpha);
            int c1 = StarTokens.alpha(bright, Math.min(1f, borderAlpha + 0.12f));
            int c2 = StarTokens.alpha(cyan, Math.min(1f, borderAlpha + 0.04f));
            int c3 = StarTokens.alpha(pink, Math.max(0.16f, borderAlpha - 0.08f));
            int cx = Math.round(panelRect.centerX());
            int cy = Math.round(panelRect.centerY());
            if (borderFlowShader == null || flowColor0 != c0 || flowColor1 != c1
                    || flowColor2 != c2 || flowColor3 != c3 || flowCenterX != cx || flowCenterY != cy) {
                borderFlowShader = new SweepGradient(cx, cy,
                        new int[] { c0, c1, c2, c3, c0 },
                        new float[] { 0f, 0.28f, 0.50f, 0.76f, 1f });
                flowColor0 = c0;
                flowColor1 = c1;
                flowColor2 = c2;
                flowColor3 = c3;
                flowCenterX = cx;
                flowCenterY = cy;
            }
            borderMatrix.setRotate(borderPhase * 360f, cx, cy);
            borderFlowShader.setLocalMatrix(borderMatrix);
            borderPaint.setShader(borderFlowShader);
        } else {
            borderPaint.setShader(null);
            borderPaint.setColor(StarTokens.alpha(accentColor, borderAlpha));
        }
        canvas.drawRoundRect(panelRect.left + inset, panelRect.top + inset,
                panelRect.right - inset, panelRect.bottom - inset,
                panelRadiusPx - inset, panelRadiusPx - inset, borderPaint);
        borderPaint.setShader(null);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (panelRect.contains(event.getX(), event.getY())) {
            if (event.getActionMasked() == MotionEvent.ACTION_UP) performClick();
            return true;
        }
        return false;
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }

    @Override
    public void onTermsRequested() {
        if (listener != null) listener.onTermsRequested();
    }

    @Override
    public void onTabSelected(MenuTab tab) {
        if (controller == null || tab == null) return;
        if (MenuTabIds.TERMS.equals(tab.id())) {
            if (listener != null) listener.onTermsRequested();
            return;
        }
        activeTab = tab;
        accent = AccentPalette.forKey(tab.accentKey());
        sidebar.setActiveTab(tab.id(), true);
        main.setTab(tab, accent, motionEnabled, cardHost, accountListener, settingsListener);
        requestLayout();
        invalidate();
    }

    @Override
    public void onCloseRequested() {
        if (listener != null) listener.onCloseRequested();
    }
}
