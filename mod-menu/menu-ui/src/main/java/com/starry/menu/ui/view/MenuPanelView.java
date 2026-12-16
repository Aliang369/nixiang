package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.GlassTier;
import com.starry.menu.ui.theme.StarTokens;

/** Full menu panel: one solid surface cut by divider lines, with a continuous rounded border. */
public final class MenuPanelView extends ViewGroup implements SidebarView.Listener, MenuMainView.Listener {
    public interface Listener {
        void onCloseRequested();
    }

    private final Context context;
    private final float density;
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF panelRect = new RectF();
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
    private ValueAnimator openAnim;
    private float openT = 1f;
    private int safeLeft, safeTop, safeRight, safeBottom;
    private int panelRadiusPx;
    private int sidebarWidthPx;

    public MenuPanelView(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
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
                account == null ? null : account.connectionState(),
                account == null ? "" : account.nickname(), motionEnabled);
        if (activeTab != null) {
            main.bind(menuController, activeTab, accent, motionEnabled, cardHost);
        }
        requestLayout();
        invalidate();
    }

    public void refreshAll() {
        if (controller == null) return;
        AccountSnapshot account = controller.account();
        sidebar.setConnection(account == null ? "" : account.connectionLabel(),
                account == null ? null : account.connectionState());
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

    public void setTier(GlassTier value) {
        if (tier == value) return;
        tier = value;
        invalidate();
    }

    public void setReduceMotion(boolean reduce) {
        boolean motion = !reduce;
        if (motionEnabled == motion) return;
        motionEnabled = motion;
        sidebar.setMotionEnabled(motion);
        main.setMotionEnabled(motion);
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
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        if (openAnim != null) { openAnim.cancel(); openAnim = null; }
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
        panelRadiusPx = (int) dp(wide ? 30f : (panelH < dp(380f) ? 20f : 26f));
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
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (panelRect.isEmpty()) return;
        fillPaint.setShader(null);
        fillPaint.setStyle(Paint.Style.FILL);
        fillPaint.setColor(tier.surface);
        canvas.drawRoundRect(panelRect, panelRadiusPx, panelRadiusPx, fillPaint);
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

        float inset = dp(0.75f);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1.5f));
        int base = StarTokens.mix(StarTokens.BRAND, StarTokens.BRAND_PALE, 0.35f);
        borderPaint.setColor(StarTokens.alpha(base, Math.min(1f, 0.55f * tier.highlightScale)));
        canvas.drawRoundRect(panelRect.left + inset, panelRect.top + inset,
                panelRect.right - inset, panelRect.bottom - inset,
                panelRadiusPx - inset, panelRadiusPx - inset, borderPaint);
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
