package com.starry.menu.ui.view;

import android.content.Context;
import android.view.View;
import android.widget.ScrollView;

import com.starry.menu.model.MenuTab;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.theme.AccentPalette;

public final class MenuContentView extends ScrollView {
    private final MenuContentBody body;
    private final float density;
    private boolean portrait;

    public MenuContentView(Context context) {
        super(context);
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setFillViewport(false);
        setVerticalScrollBarEnabled(false);
        setHorizontalScrollBarEnabled(false);
        setOverScrollMode(OVER_SCROLL_NEVER);
        setClipToPadding(false);
        setVerticalFadingEdgeEnabled(false);
        body = new MenuContentBody(context);
        addView(body, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
    }

    public void setPortrait(boolean value) {
        portrait = value;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        body.setPortrait(portrait);
        body.setViewportHeight(MeasureSpec.getSize(heightMeasureSpec));
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
    }

    public void bind(MenuController controller, MenuTab tab, AccentPalette accent, boolean motion,
                     FeatureCardView.Host host, AccountPageView.Listener accountListener,
                     SettingsPageView.Listener settingsListener) {
        body.bind(controller, tab, accent, motion, host, accountListener, settingsListener);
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
}
