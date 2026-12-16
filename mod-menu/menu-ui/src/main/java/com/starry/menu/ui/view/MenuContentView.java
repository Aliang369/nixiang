package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;
import android.widget.ScrollView;

import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuTab;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

public final class MenuContentView extends ScrollView {
    private final MenuContentBody body;
    private final Paint barPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF barRect = new RectF();
    private final float density;

    public MenuContentView(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        setFillViewport(false);
        setVerticalScrollBarEnabled(false);
        setHorizontalScrollBarEnabled(false);
        setOverScrollMode(OVER_SCROLL_NEVER);
        setClipToPadding(false);
        setVerticalFadingEdgeEnabled(false);
        body = new MenuContentBody(context);
        addView(body, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        body.setViewportHeight(MeasureSpec.getSize(heightMeasureSpec));
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
    }

    public void bind(MenuController controller, MenuTab tab, AccentPalette accent, boolean motion,
                     FeatureCardView.Host host) {
        body.bind(controller, tab, accent, motion, host);
        scrollTo(0, 0);
    }

    public void refresh() {
        body.refresh();
    }

    public void refreshCard(String itemId) {
        body.refreshCard(itemId);
    }

    public void setMotionEnabled(boolean motion) {
        body.setMotionEnabled(motion);
    }

    public void scrollToTop() {
        scrollTo(0, 0);
    }

    public void ensureCardVisible(View card) {
        if (card == null) return;
        int margin = (int) (density * 12f);
        int top = card.getTop();
        int bottom = card.getBottom();
        int viewport = getHeight();
        if (top - margin < getScrollY()) {
            smoothScrollTo(0, Math.max(0, top - margin));
        } else if (bottom + margin > getScrollY() + viewport) {
            smoothScrollTo(0, Math.max(0, bottom + margin - viewport));
        }
    }

    @Override
    protected void dispatchDraw(Canvas canvas) {
        super.dispatchDraw(canvas);
        int contentHeight = body.getHeight();
        int viewport = getHeight();
        int range = contentHeight - viewport;
        if (range <= 0 || viewport <= 0) return;
        float w = density * 4f;
        float thumb = Math.max(density * 40f, viewport * (viewport / (float) contentHeight));
        float y = getScrollY() / (float) range * (viewport - thumb);
        float right = getWidth() - density * 3f;
        barRect.set(right - w, y + density * 4f, right, y + thumb - density * 4f);
        barPaint.setColor(StarTokens.alpha(StarTokens.BRAND_SOFT, 0.34f));
        canvas.drawRoundRect(barRect, w / 2f, w / 2f, barPaint);
    }

    @Override
    protected void onScrollChanged(int l, int t, int oldl, int oldt) {
        super.onScrollChanged(l, t, oldl, oldt);
        invalidate();
    }
}
