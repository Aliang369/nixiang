package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuSection;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

final class MenuContentBody extends ViewGroup implements FeatureCardView.Host {
    private static final class Slot {
        final FeatureCardView card;
        final MenuItem item;
        int x;
        int y;
        int width;
        int height;
        Slot(FeatureCardView card, MenuItem item) {
            this.card = card;
            this.item = item;
        }
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint sectionPaint;
    private final TextPaint countPaint;
    private final TextPaint noticeTitlePaint;
    private final TextPaint noticeTextPaint;
    private final TextPaint placeholderBadgePaint;
    private final TextPaint placeholderTitlePaint;
    private final TextPaint placeholderDescPaint;
    private final TextPaint placeholderTipTitlePaint;
    private final TextPaint placeholderTipDescPaint;
    private final RectF noticeRect = new RectF();
    private final RectF noticeCloseRect = new RectF();
    private final RectF placeholderRect = new RectF();
    private final RectF placeholderBadgeRect = new RectF();
    private final RectF iconRect = new RectF();
    private final List<Slot> slots = new ArrayList<Slot>();
    private final List<Float> sectionHeaderTops = new ArrayList<Float>();
    private final List<String> sectionHeaderTitles = new ArrayList<String>();
    private final List<Integer> sectionHeaderCounts = new ArrayList<Integer>();
    private final List<Integer> sectionItemCounts = new ArrayList<Integer>();

    private MenuController controller;
    private MenuTab tab;
    private AccentPalette accent = AccentPalette.VIOLET;
    private boolean motionEnabled = true;
    private FeatureCardView.Host host;
    private int contentHeight;
    private int paddingH;
    private StaticLayout noticeLayout;
    private StaticLayout placeholderLayout;
    private StaticLayout placeholderTip1Layout;
    private StaticLayout placeholderTip2Layout;
    private int viewportHeight;
    private boolean noticePressed;
    private boolean portrait;
    private AccountPageView accountPage;
    private AccountPageView.Listener accountListener;
    private SettingsPageView settingsPage;
    private SettingsPageView.Listener settingsListener;

    MenuContentBody(Context context) {
        super(context);
        this.context = context;
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        sectionPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 11f), StarTokens.MEDIUM);
        countPaint = textPaint(StarTokens.alpha(StarTokens.INK_2, 0.66f), StarTokens.sp(context, 9.5f), StarTokens.SANS);
        noticeTitlePaint = textPaint(0xFFFFF3F3, StarTokens.sp(context, 11f), StarTokens.MEDIUM);
        noticeTextPaint = textPaint(StarTokens.alpha(0xFFFBD5D5, 0.8f), StarTokens.sp(context, 11f), StarTokens.SANS);
        placeholderBadgePaint = textPaint(0xFFF1FFF9, StarTokens.sp(context, 10f), StarTokens.MEDIUM);
        placeholderTitlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 20f), StarTokens.BOLD);
        placeholderDescPaint = textPaint(StarTokens.alpha(0xFFCECCE4, 0.78f), StarTokens.sp(context, 11f), StarTokens.SANS);
        placeholderTipTitlePaint = textPaint(StarTokens.alpha(0xFFF4F0FF, 0.95f), StarTokens.sp(context, 12f), StarTokens.MEDIUM);
        placeholderTipDescPaint = textPaint(StarTokens.alpha(0xFFCECCE4, 0.66f), StarTokens.sp(context, 10f), StarTokens.SANS);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface tf) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(tf);
        return p;
    }

    private float dp(float v) { return v * density; }

    void setPortrait(boolean value) { portrait = value; }

    void setViewportHeight(int value) {
        if (viewportHeight == value) return;
        viewportHeight = value;
        requestLayout();
    }

    void bind(MenuController menuController, MenuTab menuTab, AccentPalette palette,
              boolean motion, FeatureCardView.Host cardHost, AccountPageView.Listener pageListener,
              SettingsPageView.Listener settingsPageListener) {
        this.controller = menuController;
        this.tab = menuTab;
        this.accent = palette;
        this.motionEnabled = motion;
        this.host = cardHost;
        this.accountListener = pageListener;
        this.settingsListener = settingsPageListener;
        this.noticePressed = false;
        this.accountPage = null;
        this.settingsPage = null;
        removeAllViews();
        slots.clear();
        sectionHeaderTops.clear();
        sectionHeaderTitles.clear();
        sectionHeaderCounts.clear();
        sectionItemCounts.clear();
        placeholderRect.setEmpty();
        placeholderLayout = null;
        placeholderTip1Layout = null;
        placeholderTip2Layout = null;
        if (menuTab != null && MenuTabIds.ACCOUNT.equals(menuTab.id())) {
            accountPage = new AccountPageView(context);
            accountPage.bind(menuController, palette, motion, accountListener);
            addView(accountPage);
            requestLayout();
            invalidate();
            return;
        }
        if (menuTab != null && MenuTabIds.PREFERENCES.equals(menuTab.id())) {
            settingsPage = new SettingsPageView(context);
            settingsPage.bind(palette, motion, settingsListener);
            addView(settingsPage);
            requestLayout();
            invalidate();
            return;
        }
        Map<String, MenuItem> inputs = new HashMap<String, MenuItem>();
        for (int s = 0; s < menuTab.sections().size(); s++) {
            List<MenuItem> items = menuTab.sections().get(s).items();
            for (int i = 0; i < items.size(); i++) {
                MenuItem item = items.get(i);
                if (item.type() == ItemType.INPUT) inputs.put(item.id(), item);
            }
        }
        Map<String, MenuItem> inputActions = new HashMap<String, MenuItem>();
        Set<String> hiddenActionIds = new HashSet<String>();
        for (int s = 0; s < menuTab.sections().size(); s++) {
            List<MenuItem> items = menuTab.sections().get(s).items();
            for (int i = 0; i < items.size(); i++) {
                MenuItem item = items.get(i);
                if (item.type() == ItemType.ACTION && item.inputItemId() != null
                        && inputs.containsKey(item.inputItemId())) {
                    inputActions.put(item.inputItemId(), item);
                    hiddenActionIds.add(item.id());
                }
            }
        }
        for (int s = 0; s < menuTab.sections().size(); s++) {
            MenuSection section = menuTab.sections().get(s);
            int visibleCount = 0;
            for (int i = 0; i < section.items().size(); i++) {
                MenuItem item = section.items().get(i);
                if (hiddenActionIds.contains(item.id())) continue;
                FeatureCardView card = new FeatureCardView(context);
                MenuItem boundAction = item.type() == ItemType.INPUT ? inputActions.get(item.id()) : null;
                card.bind(controller, item, boundAction, palette, motion, this);
                addView(card);
                slots.add(new Slot(card, item));
                visibleCount++;
            }
            sectionItemCounts.add(visibleCount);
        }
        requestLayout();
        invalidate();
    }

    void refresh() {
        if (accountPage != null) accountPage.refresh();
        for (int i = 0; i < slots.size(); i++) {
            slots.get(i).card.refresh(true);
        }
        invalidate();
    }

    void refreshCard(String itemId) {
        for (int i = 0; i < slots.size(); i++) {
            if (slots.get(i).card.handlesItem(itemId)) {
                slots.get(i).card.refresh(true);
                break;
            }
        }
        invalidate();
    }

    void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        if (accountPage != null) accountPage.setMotionEnabled(motion);
        for (int i = 0; i < slots.size(); i++) {
            slots.get(i).card.setMotionEnabled(motion);
        }
        invalidate();
    }

    @Override
    public void onCardAction(FeatureCardView card, MenuItem item) {
        if (host != null) host.onCardAction(card, item);
    }

    @Override
    public void onCardFocus(FeatureCardView card, MenuItem item, boolean focused) {
        if (host != null) host.onCardFocus(card, item, focused);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (width <= 0) width = getResources().getDisplayMetrics().widthPixels;
        paddingH = (int) dp(20f);
        int innerWidth = width - paddingH * 2;
        placeholderRect.setEmpty();
        placeholderLayout = null;
        placeholderTip1Layout = null;
        placeholderTip2Layout = null;
        if (accountPage != null) {
            noticeLayout = null;
            noticeRect.setEmpty();
            noticeCloseRect.setEmpty();
            accountPage.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
            int viewport = viewportHeight > 0 ? viewportHeight : (int) dp(300f);
            contentHeight = Math.max(viewport, accountPage.getMeasuredHeight());
            setMeasuredDimension(width, contentHeight);
            return;
        }
        if (settingsPage != null) {
            noticeLayout = null;
            noticeRect.setEmpty();
            noticeCloseRect.setEmpty();
            settingsPage.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
            int viewport = viewportHeight > 0 ? viewportHeight : (int) dp(300f);
            contentHeight = Math.max(viewport, settingsPage.getMeasuredHeight());
            setMeasuredDimension(width, contentHeight);
            return;
        }
        int y = (int) dp(14f);

        noticeLayout = null;
        noticeCloseRect.setEmpty();
        if (controller != null && controller.hasNotice()) {
            int noticeTextWidth = Math.max((int) dp(80f), innerWidth - (int) dp(36f) - (int) dp(38f));
            noticeLayout = buildLayout(controller.noticeText(), noticeTextPaint, noticeTextWidth, 2);
            float noticeH = Math.max(dp(46f), dp(11f) + dp(16f) + dp(2f) + noticeLayout.getHeight() + dp(10f));
            noticeRect.set(paddingH, y, width - paddingH, y + noticeH);
            float closeCx = noticeRect.right - dp(20f);
            float closeCy = noticeRect.top + dp(20f);
            noticeCloseRect.set(closeCx - dp(22f), closeCy - dp(22f), closeCx + dp(22f), closeCy + dp(22f));
            y = (int) noticeRect.bottom + (int) dp(10f);
        } else {
            noticeRect.setEmpty();
        }

        if (tab != null && MenuTabIds.WORKSHOP.equals(tab.id()) && slots.isEmpty()) {
            int viewport = viewportHeight > 0 ? viewportHeight : (int) dp(320f);
            int top = noticeRect.isEmpty() ? 0 : (int) Math.ceil(noticeRect.bottom + dp(10f));
            int height = Math.max(viewport, top + (int) dp(270f));
            placeholderRect.set(0f, top, width, height);
            int contentWidth = Math.min((int) (width - dp(40f)), (int) dp(430f));
            contentWidth = Math.max((int) dp(120f), contentWidth);
            placeholderLayout = buildLayout(context.getString(R.string.workshop_placeholder_desc),
                    placeholderDescPaint, contentWidth, 2);
            placeholderTip1Layout = buildLayout(context.getString(R.string.workshop_tip_main_desc),
                    placeholderTipDescPaint, contentWidth, 2);
            placeholderTip2Layout = buildLayout(context.getString(R.string.workshop_tip_extend_desc),
                    placeholderTipDescPaint, contentWidth, 2);
            contentHeight = height;
            setMeasuredDimension(width, contentHeight);
            return;
        }

        sectionHeaderTops.clear();
        sectionHeaderTitles.clear();
        sectionHeaderCounts.clear();
        int index = 0;
        int gap = (int) dp(12f);
        int cardWidth = (innerWidth - gap) / 2;
        boolean showSectionHeaders = tab != null && !MenuTabIds.GAMEPLAY.equals(tab.id());
        for (int s = 0; s < tab.sections().size(); s++) {
            MenuSection section = tab.sections().get(s);
            int itemCount = s < sectionItemCounts.size()
                    ? sectionItemCounts.get(s) : section.items().size();
            if (itemCount == 0) continue;
            if (showSectionHeaders) {
                y += (s == 0 ? 0 : (int) dp(6f));
                sectionHeaderTops.add((float) y);
                sectionHeaderTitles.add(section.title());
                sectionHeaderCounts.add(itemCount);
                y += (int) dp(26f);
            } else if (s > 0) {
                y += gap;
            }
            int rowStart = index;
            if (portrait || itemCount == 1) {
                for (int i = 0; i < itemCount; i++) {
                    Slot slot = slots.get(rowStart + i);
                    slot.card.measure(MeasureSpec.makeMeasureSpec(innerWidth, MeasureSpec.EXACTLY),
                            MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
                    slot.x = paddingH;
                    slot.y = y;
                    slot.width = innerWidth;
                    slot.height = slot.card.getMeasuredHeight();
                    y += slot.height + gap;
                }
            } else {
                for (int r = 0; r < itemCount; r += 2) {
                    int rowHeight = 0;
                    int count = Math.min(2, itemCount - r);
                    if (count == 1) {
                        Slot slot = slots.get(rowStart + r);
                        slot.card.measure(MeasureSpec.makeMeasureSpec(innerWidth, MeasureSpec.EXACTLY),
                                MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
                        slot.x = paddingH;
                        slot.y = y;
                        slot.width = innerWidth;
                        slot.height = slot.card.getMeasuredHeight();
                        y += slot.height + gap;
                        continue;
                    }
                    for (int c = 0; c < count; c++) {
                        Slot slot = slots.get(rowStart + r + c);
                        slot.card.measure(MeasureSpec.makeMeasureSpec(cardWidth, MeasureSpec.EXACTLY),
                                MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
                        slot.x = paddingH + c * (cardWidth + gap);
                        slot.y = y;
                        slot.width = cardWidth;
                        slot.height = slot.card.getMeasuredHeight();
                        if (slot.height > rowHeight) rowHeight = slot.height;
                    }
                    for (int c = 0; c < count; c++) {
                        slots.get(rowStart + r + c).height = rowHeight;
                    }
                    y += rowHeight + gap;
                }
            }
            index += itemCount;
        }
        contentHeight = Math.max(y + (int) dp(14f), (int) dp(200f));
        setMeasuredDimension(width, contentHeight);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (accountPage != null) {
            accountPage.layout(0, 0, getWidth(), getHeight());
        }
        if (settingsPage != null) {
            settingsPage.layout(0, 0, getWidth(), getHeight());
        }
        for (int i = 0; i < slots.size(); i++) {
            Slot slot = slots.get(i);
            slot.card.layout(slot.x, slot.y, slot.x + slot.width, slot.y + slot.height);
        }
    }

    private StaticLayout buildLayout(CharSequence text, TextPaint tp, int width, int maxLines) {
        return TextLayouts.build(text, tp, width, maxLines, 1.2f);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (controller == null || tab == null) return;
        drawNotice(canvas);
        if (!placeholderRect.isEmpty()) drawPlaceholder(canvas);
        drawSections(canvas);
    }

    private void drawPlaceholder(Canvas canvas) {
        float cx = placeholderRect.centerX();
        float contentWidth = Math.max(dp(80f), Math.min(placeholderRect.width() - dp(40f), dp(430f)));
        float iconR = dp(21f);
        float badgeH = dp(22f);
        float descH = placeholderLayout == null ? 0f : placeholderLayout.getHeight();
        float titleH = placeholderTitlePaint.descent() - placeholderTitlePaint.ascent();
        float tipTitleH = placeholderTipTitlePaint.descent() - placeholderTipTitlePaint.ascent();
        float tip1H = placeholderTip1Layout == null ? 0f : placeholderTip1Layout.getHeight();
        float tip2H = placeholderTip2Layout == null ? 0f : placeholderTip2Layout.getHeight();
        float total = iconR * 2f + dp(12f) + badgeH + dp(10f) + titleH
                + (descH > 0f ? dp(6f) + descH : 0f) + dp(18f)
                + tipTitleH + (tip1H > 0f ? dp(3f) + tip1H : 0f) + dp(14f)
                + tipTitleH + (tip2H > 0f ? dp(3f) + tip2H : 0f);
        float top = placeholderRect.centerY() - total / 2f;

        float iconCy = top + iconR;
        paint.setAlpha(255);
        paint.setShader(new RadialGradient(cx, iconCy, iconR + dp(16f),
                new int[] { StarTokens.alpha(accent.accent, 0.20f), 0x00FFFFFF },
                new float[] { 0f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, iconCy, iconR + dp(16f), paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(accent.accent, 0.16f));
        canvas.drawCircle(cx, iconCy, iconR, paint);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(accent.bright, 0.40f));
        canvas.drawCircle(cx, iconCy, iconR, borderPaint);
        float iconSize = dp(20f);
        iconRect.set(cx - iconSize / 2f, iconCy - iconSize / 2f, cx + iconSize / 2f, iconCy + iconSize / 2f);
        StarIcons.draw(canvas, "sparkle", iconRect, accent.bright, iconStroke, iconFill);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.85f));
        canvas.drawCircle(cx + iconR * 0.72f, iconCy - iconR * 0.72f, dp(1.6f), paint);

        float badgeTop = top + iconR * 2f + dp(12f);
        String badge = context.getString(R.string.workshop_placeholder_badge);
        placeholderBadgePaint.setColor(0xFFF1FFF9);
        float dotR = dp(2.2f);
        float dotGap = dp(5f);
        float badgePad = dp(11f);
        float badgeTextW = placeholderBadgePaint.measureText(badge);
        float badgeW = dotR * 2f + dotGap + badgeTextW + badgePad * 2f;
        float badgeLeft = cx - badgeW / 2f;
        placeholderBadgeRect.set(badgeLeft, badgeTop, badgeLeft + badgeW, badgeTop + badgeH);
        paint.setColor(StarTokens.alpha(accent.accent, 0.16f));
        canvas.drawRoundRect(placeholderBadgeRect, badgeH / 2f, badgeH / 2f, paint);
        borderPaint.setColor(StarTokens.alpha(accent.bright, 0.28f));
        canvas.drawRoundRect(placeholderBadgeRect, badgeH / 2f, badgeH / 2f, borderPaint);
        float badgeCy = placeholderBadgeRect.centerY();
        paint.setColor(accent.bright);
        canvas.drawCircle(badgeLeft + badgePad + dotR, badgeCy, dotR, paint);
        float badgeBaseline = badgeCy - (placeholderBadgePaint.ascent() + placeholderBadgePaint.descent()) / 2f;
        canvas.drawText(badge, 0, badge.length(), badgeLeft + badgePad + dotR * 2f + dotGap,
                badgeBaseline, placeholderBadgePaint);

        float titleTop = badgeTop + badgeH + dp(10f);
        placeholderTitlePaint.setColor(0xFFFFFFFF);
        CharSequence title = TextUtils.ellipsize(context.getString(R.string.workshop_placeholder_title),
                placeholderTitlePaint, contentWidth, TextUtils.TruncateAt.END);
        float titleW = placeholderTitlePaint.measureText(title, 0, title.length());
        canvas.drawText(title, 0, title.length(), cx - titleW / 2f,
                titleTop - placeholderTitlePaint.ascent(), placeholderTitlePaint);
        float descTop = titleTop + titleH + dp(6f);
        drawCenteredLayout(canvas, placeholderLayout, placeholderDescPaint, cx, descTop);

        float tipTop = descTop + descH + dp(18f);
        drawCenteredLine(canvas, context.getString(R.string.workshop_tip_main_title),
                placeholderTipTitlePaint, cx, tipTop, contentWidth);
        float tip1Top = tipTop + tipTitleH + dp(3f);
        drawCenteredLayout(canvas, placeholderTip1Layout, placeholderTipDescPaint, cx, tip1Top);
        float tip2Top = tip1Top + tip1H + dp(14f);
        drawCenteredLine(canvas, context.getString(R.string.workshop_tip_extend_title),
                placeholderTipTitlePaint, cx, tip2Top, contentWidth);
        float tip2DescTop = tip2Top + tipTitleH + dp(3f);
        drawCenteredLayout(canvas, placeholderTip2Layout, placeholderTipDescPaint, cx, tip2DescTop);
    }

    private void drawCenteredLine(Canvas canvas, CharSequence text, TextPaint tp, float cx, float top, float maxWidth) {
        CharSequence line = TextUtils.ellipsize(text, tp, Math.max(dp(20f), maxWidth), TextUtils.TruncateAt.END);
        float w = tp.measureText(line, 0, line.length());
        canvas.drawText(line, 0, line.length(), cx - w / 2f, top - tp.ascent(), tp);
    }

    private void drawCenteredLayout(Canvas canvas, StaticLayout layout, TextPaint tp, float cx, float top) {
        if (layout == null) return;
        for (int i = 0; i < layout.getLineCount(); i++) {
            CharSequence line = layout.getText().subSequence(layout.getLineStart(i), layout.getLineEnd(i));
            float w = tp.measureText(line, 0, line.length());
            canvas.drawText(line, 0, line.length(), cx - w / 2f, top + layout.getLineBaseline(i), tp);
        }
    }

    private void drawNotice(Canvas canvas) {
        if (!controller.hasNotice() || noticeRect.isEmpty()) return;
        float radius = dp(16f);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFF3A1B2C, 0.78f));
        canvas.drawRoundRect(noticeRect, radius, radius, paint);
        borderPaint.setColor(StarTokens.alpha(StarTokens.DANGER, 0.55f));
        canvas.drawRoundRect(noticeRect, radius, radius, borderPaint);
        iconRect.set(noticeRect.left + dp(11f), noticeRect.top + dp(11f),
                noticeRect.left + dp(26f), noticeRect.top + dp(26f));
        StarIcons.draw(canvas, "alert", iconRect, 0xFFFBD5D5, iconStroke, iconFill);
        float tx = noticeRect.left + dp(36f);
        float titleTop = noticeRect.top + dp(10f);
        canvas.drawText(controller.noticeTitle(), tx, titleTop - noticeTitlePaint.ascent(), noticeTitlePaint);
        if (noticeLayout != null) {
            canvas.save();
            canvas.translate(tx, titleTop + dp(17f));
            noticeLayout.draw(canvas);
            canvas.restore();
        }
        float closeCx = noticeRect.right - dp(20f);
        float closeCy = noticeRect.top + dp(20f);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, noticePressed ? 0.12f : 0.05f));
        canvas.drawCircle(closeCx, closeCy, dp(11f), paint);
        iconRect.set(closeCx - dp(6f), closeCy - dp(6f), closeCx + dp(6f), closeCy + dp(6f));
        StarIcons.draw(canvas, "close", iconRect, 0xFFFBD5D5, iconStroke, iconFill);
    }

    private void drawSections(Canvas canvas) {
        for (int i = 0; i < sectionHeaderTops.size(); i++) {
            float top = sectionHeaderTops.get(i);
            float dotCx = paddingH + dp(3.5f);
            float dotCy = top + dp(12.5f);
            paint.setAlpha(255); paint.setShader(new RadialGradient(dotCx, dotCy, dp(7f),
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.9f), StarTokens.alpha(accent.bright, 0.55f), 0x00FFFFFF },
                    new float[] { 0f, 0.35f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawCircle(dotCx, dotCy, dp(7f), paint);
            paint.setShader(null);
            paint.setColor(0xFFFFFFFF);
            canvas.drawCircle(dotCx, dotCy, dp(2.2f), paint);
            String title = sectionHeaderTitles.get(i);
            sectionPaint.setAlpha(255); sectionPaint.setShader(new LinearGradient(paddingH + dp(14f), 0f, getWidth() - paddingH, 0f,
                    new int[] { 0xF2FFFFFF, 0xD6C4B5FD, 0xCCBAE6FD }, null, Shader.TileMode.CLAMP));
            float baseline = top + dp(6f) - sectionPaint.ascent();
            canvas.drawText(title, paddingH + dp(14f), baseline, sectionPaint);
            sectionPaint.setShader(null);
            String count = context.getString(R.string.menu_item_count, sectionHeaderCounts.get(i));
            float cw = countPaint.measureText(count);
            canvas.drawText(count, getWidth() - paddingH - cw, baseline, countPaint);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (controller != null && controller.hasNotice() && !noticeCloseRect.isEmpty()) {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    if (noticeCloseRect.contains(event.getX(), event.getY())) {
                        noticePressed = true;
                        invalidate();
                        return true;
                    }
                    break;
                case MotionEvent.ACTION_UP:
                    if (noticePressed) {
                        noticePressed = false;
                        if (noticeCloseRect.contains(event.getX(), event.getY())) {
                            performClick();
                            controller.dismissNotice();
                        }
                        invalidate();
                        return true;
                    }
                    break;
                case MotionEvent.ACTION_CANCEL:
                    if (noticePressed) {
                        noticePressed = false;
                        invalidate();
                        return true;
                    }
                    break;
                default:
                    break;
            }
        }
        return super.onTouchEvent(event);
    }
}
