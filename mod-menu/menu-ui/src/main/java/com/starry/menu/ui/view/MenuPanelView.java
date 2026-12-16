package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.draw.BackdropSource;
import com.starry.menu.ui.draw.BlurEngine;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.GlassTier;
import com.starry.menu.ui.theme.StarTokens;

public final class MenuPanelView extends ViewGroup implements SidebarView.Listener, MenuMainView.Listener {
    public interface Listener {
        void onCloseRequested();
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF panelRect = new RectF();
    private final RectF borderRect = new RectF();
    private final Path clipPath = new Path();
    private final SidebarView sidebar;
    private final MenuMainView main;
    private MenuController controller;
    private FeatureCardView.Host cardHost;
    private Listener listener;
    private MenuTab activeTab;
    private AccentPalette accent = AccentPalette.VIOLET;
    private GlassTier tier = GlassTier.STANDARD;
    private boolean motionEnabled = true;
    private boolean attachedDecor;
    private float phase = 0.25f;
    private ValueAnimator decorAnim;
    private ValueAnimator openAnim;
    private float openT = 1f;
    private BackdropSource backdropSource;
    private Bitmap blurBitmap;
    private int blurTargetW;
    private int blurTargetH;
    private int safeLeft, safeTop, safeRight, safeBottom;
    private int panelRadiusPx;
    private int sidebarWidthPx;
    private boolean blurScheduled;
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
        density = context.getResources().getDisplayMetrics().density;
        setWillNotDraw(false);
        setClipChildren(false);
        sidebar = new SidebarView(context);
        sidebar.setListener(this);
        main = new MenuMainView(context);
        main.setListener(this);
        addView(sidebar);
        addView(main);
        borderPaint.setStyle(Paint.Style.STROKE);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void setBackdropSource(BackdropSource value) {
        backdropSource = value;
        blurBitmap = null;
        scheduleBlurCapture();
    }

    public void setSafeInsets(int left, int top, int right, int bottom) {
        if (safeLeft == left && safeTop == top && safeRight == right && safeBottom == bottom) return;
        safeLeft = left; safeTop = top; safeRight = right; safeBottom = bottom;
        requestLayout();
    }

    public void bind(MenuController menuController, FeatureCardView.Host host, Listener panelListener) {
        this.controller = menuController;
        this.cardHost = host;
        this.listener = panelListener;
        MenuManifest manifest = menuController.manifest();
        activeTab = manifest.tabs().isEmpty() ? null : manifest.tabs().get(0);
        for (int i = 0; i < manifest.tabs().size(); i++) {
            if (MenuTabIds.GAMEPLAY.equals(manifest.tabs().get(i).id())) {
                activeTab = manifest.tabs().get(i);
                break;
            }
        }
        if (activeTab != null) accent = AccentPalette.forKey(activeTab.accentKey());
        tier = menuController.currentTier();
        motionEnabled = !menuController.reduceMotion();
        AccountSnapshot account = menuController.account();
        sidebar.bind(manifest, activeTab == null ? "" : activeTab.id(),
                account == null ? "" : account.connectionLabel(),
                account == null ? null : account.connectionState(), motionEnabled);
        if (activeTab != null) {
            main.bind(menuController, activeTab, accent, motionEnabled, cardHost);
        }
        startDecorIfNeeded();
        requestLayout();
        invalidate();
    }

    public void refreshAll() {
        if (controller == null) return;
        AccountSnapshot account = controller.account();
        sidebar.setConnection(account == null ? "" : account.connectionLabel(),
                account == null ? null : account.connectionState());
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

    public void setTier(GlassTier value) {
        if (tier == value) return;
        tier = value;
        scheduleBlurCapture();
        invalidate();
    }

    public void setReduceMotion(boolean reduce) {
        boolean motion = !reduce;
        if (motionEnabled == motion) return;
        motionEnabled = motion;
        sidebar.setMotionEnabled(motion);
        main.setMotionEnabled(motion);
        if (motion) startDecorIfNeeded(); else stopDecor();
        invalidate();
    }

    public void ensureCardVisible(FeatureCardView card) {
        main.ensureCardVisible(card);
    }

    public void setOpen(boolean open, boolean animate) {
        if (openAnim != null) { openAnim.cancel(); openAnim = null; }
        if (open) setVisibility(VISIBLE);
        if (!animate || !motionEnabled) {
            openT = open ? 1f : 0f;
            applyOpenTransform();
            if (!open) setVisibility(INVISIBLE);
            return;
        }
        openAnim = ValueAnimator.ofFloat(openT, open ? 1f : 0f);
        openAnim.setDuration(open ? 420L : 280L);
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
            }, 290L);
        }
    }

    private void applyOpenTransform() {
        float scale = 0.975f + 0.025f * openT;
        setScaleX(scale);
        setScaleY(scale);
        setTranslationY((1f - openT) * dp(20f));
        setAlpha(openT);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        attachedDecor = true;
        startDecorIfNeeded();
        scheduleBlurCapture();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        attachedDecor = false;
        stopDecor();
        removeCallbacks(captureTask);
        if (openAnim != null) { openAnim.cancel(); openAnim = null; }
    }

    private void startDecorIfNeeded() {
        if (!motionEnabled || !attachedDecor || decorAnim != null) return;
        decorAnim = ValueAnimator.ofFloat(0f, 1f);
        decorAnim.setDuration(14000L);
        decorAnim.setRepeatCount(ValueAnimator.INFINITE);
        decorAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                phase = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        decorAnim.start();
    }

    private void stopDecor() {
        if (decorAnim != null) { decorAnim.cancel(); decorAnim = null; }
        phase = 0.25f;
    }

    private void scheduleBlurCapture() {
        if (blurScheduled) return;
        blurScheduled = true;
        removeCallbacks(captureTask);
        post(captureTask);
    }

    private void captureBackdrop() {
        if (backdropSource == null || panelRect.width() < 2f || panelRect.height() < 2f) return;
        int tw = Math.max(8, Math.round(panelRect.width() / tier.blurDownscale));
        int th = Math.max(8, Math.round(panelRect.height() / tier.blurDownscale));
        Bitmap raw = backdropSource.capture(tw, th);
        if (raw == null) {
            blurBitmap = null;
            invalidate();
            return;
        }
        int radius = Math.max(1, Math.round(tier.blurRadiusDp / tier.blurDownscale * 1.5f));
        blurBitmap = BlurEngine.blur(raw, radius);
        blurTargetW = tw;
        blurTargetH = th;
        invalidate();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        boolean landscape = width > height;
        float side = dp(landscape ? 12f : 10f);
        float top = dp(landscape ? 10f : 12f);
        float bottom = dp(landscape ? 10f : 10f);
        panelRect.set(safeLeft + side, safeTop + top, width - safeRight - side, height - safeBottom - bottom);
        if (panelRect.width() < dp(120f)) panelRect.right = panelRect.left + Math.max(dp(120f), width - safeLeft - safeRight - side);
        if (panelRect.height() < dp(120f)) panelRect.bottom = panelRect.top + Math.max(dp(120f), height - safeTop - safeBottom - top);
        int panelW = Math.round(panelRect.width());
        int panelH = Math.round(panelRect.height());
        boolean wide = panelW >= dp(720f);
        panelRadiusPx = (int) dp(wide ? 34f : (panelH < dp(380f) ? 24f : 30f));
        int preferredSidebar = sidebar.computePreferredWidth();
        int maxSidebar = Math.max((int) dp(104f), Math.round(panelW * 0.42f));
        sidebarWidthPx = Math.max((int) dp(104f), Math.min(preferredSidebar, maxSidebar));
        int mainW = Math.max(0, panelW - sidebarWidthPx);
        main.setShortMode(panelH < dp(430f));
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
        if (blurBitmap == null || blurTargetW != Math.max(8, Math.round(panelRect.width() / tier.blurDownscale))
                || blurTargetH != Math.max(8, Math.round(panelRect.height() / tier.blurDownscale))) {
            scheduleBlurCapture();
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (panelRect.isEmpty()) return;
        float radius = panelRadiusPx;
        clipPath.reset();
        clipPath.addRoundRect(panelRect, radius, radius, Path.Direction.CW);
        canvas.save();
        canvas.clipPath(clipPath);

        if (blurBitmap != null && !blurBitmap.isRecycled()) {
            bitmapPaint.setAlpha(235);
            canvas.drawBitmap(blurBitmap, null, panelRect, bitmapPaint);
        }
        paint.setAlpha(255); paint.setShader(new LinearGradient(panelRect.left, panelRect.top, panelRect.right, panelRect.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, tier.panelTopAlpha),
                        StarTokens.alpha(StarTokens.BRAND_SOFT, tier.panelTopAlpha * 0.65f),
                        StarTokens.alpha(0xFF372E7A, 0.32f + (tier == GlassTier.RICH ? 0.08f : 0f)),
                        StarTokens.alpha(0xFF111334, tier.panelBottomAlpha) },
                new float[] { 0f, 0.28f, 0.56f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(panelRect, paint);
        paint.setShader(null);

        // aurora blobs inside the panel
        drawAurora(canvas, panelRect.left - dp(40f), panelRect.top - dp(60f), dp(320f), accent.accent, 0.42f, 0f);
        drawAurora(canvas, panelRect.right - dp(60f), panelRect.top + panelRect.height() * 0.18f, dp(280f),
                StarTokens.AURORA_CYAN, 0.30f, 0.33f);
        drawAurora(canvas, panelRect.left + panelRect.width() * 0.34f, panelRect.bottom - dp(60f), dp(300f),
                StarTokens.AURORA_PINK, 0.26f, 0.66f);

        // twinkling sparks
        float[] sparkX = new float[] { 0.12f, 0.34f, 0.66f, 0.87f, 0.24f, 0.54f, 0.78f, 0.08f };
        float[] sparkY = new float[] { 0.13f, 0.06f, 0.11f, 0.24f, 0.74f, 0.84f, 0.69f, 0.44f };
        for (int i = 0; i < sparkX.length; i++) {
            float x = panelRect.left + panelRect.width() * sparkX[i];
            float y = panelRect.top + panelRect.height() * sparkY[i];
            float tw = motionEnabled ? 0.5f + 0.5f * (float) Math.sin((phase * 6.28f * 2.2f) + i * 0.9f) : 0.55f;
            float r = dp(2.2f);
            paint.setAlpha(255); paint.setShader(new RadialGradient(x, y, dp(9f),
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.55f + 0.35f * tw), 0x00FFFFFF },
                    new float[] { 0f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawCircle(x, y, dp(9f), paint);
            paint.setShader(null);
            paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.30f + 0.5f * tw));
            canvas.drawCircle(x, y, r * (0.75f + 0.35f * tw), paint);
        }

        // top gloss
        paint.setAlpha(255); paint.setShader(new LinearGradient(panelRect.left, panelRect.top, panelRect.left, panelRect.top + dp(120f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.06f * tier.highlightScale), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRect(panelRect.left, panelRect.top, panelRect.right, panelRect.top + dp(120f), paint);
        paint.setShader(null);
        canvas.restore();

        // outer glow + flowing border
        StarPaint.drawGlow(canvas, panelRect, radius, accent.accent, 1.2f, glowPaint);
        borderRect.set(panelRect.left + dp(0.75f), panelRect.top + dp(0.75f),
                panelRect.right - dp(0.75f), panelRect.bottom - dp(0.75f));
        LinearGradient flow = new LinearGradient(panelRect.left, panelRect.top, panelRect.right, panelRect.bottom,
                new int[] { StarTokens.alpha(accent.accent, 0.9f), StarTokens.alpha(StarTokens.AURORA_CYAN, 0.72f),
                        StarTokens.alpha(StarTokens.AURORA_PINK, 0.72f), StarTokens.alpha(StarTokens.AURORA_GOLD, 0.62f),
                        StarTokens.alpha(accent.accent, 0.9f) },
                new float[] { 0f, 0.25f, 0.5f, 0.75f, 1f }, Shader.TileMode.REPEAT);
        Matrix matrix = new Matrix();
        matrix.setTranslate((phase - 0.5f) * panelRect.width() * 2f, (phase - 0.5f) * panelRect.height() * 0.6f);
        flow.setLocalMatrix(matrix);
        borderPaint.setAlpha(255); borderPaint.setShader(flow);
        borderPaint.setStrokeWidth(dp(1.5f));
        canvas.drawRoundRect(borderRect, radius - dp(0.75f), radius - dp(0.75f), borderPaint);
        borderPaint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, Math.min(1f, 0.28f * tier.highlightScale)));
        RectF inner = new RectF(panelRect.left + dp(1.6f), panelRect.top + dp(1.6f),
                panelRect.right - dp(1.6f), panelRect.bottom - dp(1.6f));
        canvas.drawRoundRect(inner, radius - dp(1.6f), radius - dp(1.6f), borderPaint);
    }

    private void drawAurora(Canvas canvas, float cx, float cy, float radius, int color, float alpha, float offset) {
        float drift = motionEnabled ? (float) Math.sin((phase + offset) * Math.PI * 2f) : 0f;
        float x = cx + drift * dp(16f);
        float y = cy + (float) Math.cos((phase + offset) * Math.PI * 2f) * dp(18f) * (motionEnabled ? 1f : 0f);
        paint.setAlpha(255); paint.setShader(new RadialGradient(x, y, radius,
                new int[] { StarTokens.alpha(color, alpha), StarTokens.alpha(color, alpha * 0.45f), 0x00FFFFFF },
                new float[] { 0f, 0.45f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(x, y, radius, paint);
        paint.setShader(null);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        // Consume taps inside the panel so blank panel areas never fall through to the scrim.
        if (panelRect.contains(event.getX(), event.getY())) {
            if (event.getActionMasked() == MotionEvent.ACTION_UP) {
                performClick();
            }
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
    public void onTabSelected(MenuTab tab) {
        if (controller == null || tab == null) return;
        activeTab = tab;
        accent = AccentPalette.forKey(tab.accentKey());
        sidebar.setActiveTab(tab.id(), true);
        main.setTab(tab, accent, motionEnabled, cardHost);
        requestLayout();
        invalidate();
    }

    @Override
    public void onCloseRequested() {
        if (listener != null) listener.onCloseRequested();
    }
}
