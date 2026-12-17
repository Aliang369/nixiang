package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.Build;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuSection;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.StarPaint;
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
    private final TextPaint eyebrowPaint;
    private final TextPaint heroTitlePaint;
    private final TextPaint heroMetaPaint;
    private final TextPaint heroStrongPaint;
    private final TextPaint sectionPaint;
    private final TextPaint countPaint;
    private final TextPaint noticeTitlePaint;
    private final TextPaint noticeTextPaint;
    private final TextPaint placeholderTitlePaint;
    private final TextPaint placeholderDescPaint;
    private final RectF heroRect = new RectF();
    private final RectF noticeRect = new RectF();
    private final RectF noticeCloseRect = new RectF();
    private final RectF placeholderRect = new RectF();
    private final RectF placeholderBorderRect = new RectF();
    private final RectF artRect = new RectF();
    private final RectF iconRect = new RectF();
    private final RectF scratch = new RectF();
    private final Path clipPath = new Path();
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
    private float phase = 0.18f;
    private ValueAnimator phaseAnim;
    private boolean noticePressed;
    private boolean portrait;

    MenuContentBody(Context context) {
        super(context);
        this.context = context;
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        eyebrowPaint = textPaint(StarTokens.alpha(0xFFDDD6FE, 0.72f), StarTokens.sp(context, 9.5f), StarTokens.MEDIUM);
        heroTitlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 20f), StarTokens.BOLD);
        heroMetaPaint = textPaint(StarTokens.INK_2, StarTokens.sp(context, 11f), StarTokens.SANS);
        heroStrongPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 15f), StarTokens.BOLD);
        sectionPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 11f), StarTokens.MEDIUM);
        countPaint = textPaint(StarTokens.alpha(StarTokens.INK_2, 0.66f), StarTokens.sp(context, 9.5f), StarTokens.SANS);
        noticeTitlePaint = textPaint(0xFFFFF3F3, StarTokens.sp(context, 11f), StarTokens.MEDIUM);
        noticeTextPaint = textPaint(StarTokens.alpha(0xFFFBD5D5, 0.8f), StarTokens.sp(context, 11f), StarTokens.SANS);
        placeholderTitlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 15f), StarTokens.BOLD);
        placeholderDescPaint = textPaint(StarTokens.alpha(0xFFCECCE4, 0.78f), StarTokens.sp(context, 10.5f), StarTokens.SANS);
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

    void bind(MenuController menuController, MenuTab menuTab, AccentPalette palette,
              boolean motion, FeatureCardView.Host cardHost) {
        this.controller = menuController;
        this.tab = menuTab;
        this.accent = palette;
        this.motionEnabled = motion;
        this.host = cardHost;
        this.noticePressed = false;
        removeAllViews();
        slots.clear();
        sectionHeaderTops.clear();
        sectionHeaderTitles.clear();
        sectionHeaderCounts.clear();
        sectionItemCounts.clear();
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
        if (motion) startPhase(); else stopPhase();
        requestLayout();
        invalidate();
    }

    void refresh() {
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
        for (int i = 0; i < slots.size(); i++) {
            slots.get(i).card.setMotionEnabled(motion);
        }
        if (motion) startPhase(); else stopPhase();
        invalidate();
    }

    private void startPhase() {
        if (phaseAnim != null) return;
        phaseAnim = ValueAnimator.ofFloat(0f, 1f);
        phaseAnim.setDuration(9000L);
        phaseAnim.setRepeatCount(ValueAnimator.INFINITE);
        phaseAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                phase = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        phaseAnim.start();
    }

    private void stopPhase() {
        if (phaseAnim != null) {
            phaseAnim.cancel();
            phaseAnim = null;
        }
        phase = 0.18f;
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        stopPhase();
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
        int y;
        if (tab != null && MenuTabIds.GAMEPLAY.equals(tab.id())) {
            heroRect.setEmpty();
            y = (int) dp(14f);
        } else {
            y = (int) dp(3f);
            float heroHeight = dp(122f);
            heroRect.set(paddingH, y, width - paddingH, y + heroHeight);
            y = (int) heroRect.bottom + (int) dp(14f);
        }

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
            float placeholderHeight = dp(148f);
            placeholderRect.set(paddingH, y, width - paddingH, y + placeholderHeight);
            int descWidth = Math.max((int) dp(80f), (int) placeholderRect.width() - (int) dp(40f));
            placeholderLayout = buildLayout(context.getString(R.string.workshop_placeholder_desc),
                    placeholderDescPaint, descWidth, 2);
            y = (int) placeholderRect.bottom + (int) dp(14f);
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
        if (!heroRect.isEmpty()) drawHero(canvas);
        drawNotice(canvas);
        if (!placeholderRect.isEmpty()) drawPlaceholder(canvas);
        drawSections(canvas);
    }

    private void drawPlaceholder(Canvas canvas) {
        float radius = dp(20f);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(accent.accent, 0.10f));
        canvas.drawRoundRect(placeholderRect, radius, radius, paint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(0f, placeholderRect.top, 0f, placeholderRect.top + dp(28f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.08f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(placeholderRect, radius, radius, paint);
        paint.setShader(null);
        float stroke = dp(1f);
        float inset = stroke / 2f;
        placeholderBorderRect.set(placeholderRect.left + inset, placeholderRect.top + inset,
                placeholderRect.right - inset, placeholderRect.bottom - inset);
        borderPaint.setStrokeWidth(stroke);
        borderPaint.setColor(StarTokens.alpha(accent.bright, 0.22f));
        float borderRadius = Math.max(0f, radius - inset);
        canvas.drawRoundRect(placeholderBorderRect, borderRadius, borderRadius, borderPaint);

        float cx = placeholderRect.centerX();
        float iconCy = placeholderRect.top + dp(40f);
        paint.setAlpha(255);
        paint.setShader(new RadialGradient(cx, iconCy, dp(34f),
                new int[] { StarTokens.alpha(accent.accent, 0.22f), 0x00FFFFFF },
                new float[] { 0f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, iconCy, dp(34f), paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(accent.accent, 0.18f));
        canvas.drawCircle(cx, iconCy, dp(20f), paint);
        borderPaint.setColor(StarTokens.alpha(accent.bright, 0.36f));
        canvas.drawCircle(cx, iconCy, dp(20f), borderPaint);
        float iconSize = dp(20f);
        iconRect.set(cx - iconSize / 2f, iconCy - iconSize / 2f, cx + iconSize / 2f, iconCy + iconSize / 2f);
        StarIcons.draw(canvas, "sparkle", iconRect, accent.bright, iconStroke, iconFill);

        placeholderTitlePaint.setAlpha(255);
        placeholderTitlePaint.setColor(0xFFFBF9FF);
        CharSequence titleText = TextUtils.ellipsize(context.getString(R.string.workshop_placeholder_title),
                placeholderTitlePaint, Math.max(dp(40f), placeholderRect.width() - dp(28f)),
                TextUtils.TruncateAt.END);
        float titleWidth = placeholderTitlePaint.measureText(titleText, 0, titleText.length());
        float titleTop = placeholderRect.top + dp(70f);
        canvas.drawText(titleText, 0, titleText.length(), cx - titleWidth / 2f,
                titleTop - placeholderTitlePaint.ascent(), placeholderTitlePaint);

        if (placeholderLayout != null) {
            float descTop = placeholderRect.top + dp(92f);
            for (int i = 0; i < placeholderLayout.getLineCount(); i++) {
                CharSequence line = placeholderLayout.getText().subSequence(
                        placeholderLayout.getLineStart(i), placeholderLayout.getLineEnd(i));
                float lineWidth = placeholderDescPaint.measureText(line, 0, line.length());
                canvas.drawText(line, 0, line.length(), cx - lineWidth / 2f,
                        descTop + placeholderLayout.getLineBaseline(i), placeholderDescPaint);
            }
        }
    }

    private void drawHero(Canvas canvas) {
        float radius = dp(28f);
        canvas.save();
        clipPath.reset();
        clipPath.addRoundRect(heroRect, radius, radius, Path.Direction.CW);
        canvas.clipPath(clipPath);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(accent.accent, 0.16f));
        canvas.drawRect(heroRect, paint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(heroRect.left, heroRect.top, heroRect.right, heroRect.bottom,
                new int[] { StarTokens.alpha(accent.accent, 0.30f),
                        StarTokens.alpha(StarTokens.AURORA_CYAN, 0.12f),
                        StarTokens.alpha(StarTokens.AURORA_PINK, 0.10f),
                        StarTokens.alpha(StarTokens.AURORA_GOLD, 0.06f) },
                new float[] { 0f, 0.42f, 0.72f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(heroRect, paint);
        paint.setShader(null);
        float drift = (float) Math.sin(phase * Math.PI * 2f) * dp(8f);
        float glowR = dp(96f);
        float glowCx = heroRect.right - dp(48f) + drift;
        float glowCy = heroRect.top + dp(10f);
        paint.setAlpha(255);
        paint.setShader(new RadialGradient(glowCx, glowCy, glowR,
                new int[] { StarTokens.alpha(accent.bright, 0.22f), 0x00FFFFFF },
                new float[] { 0f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(glowCx, glowCy, glowR, paint);
        paint.setShader(null);
        float bandX = heroRect.left - heroRect.width() * 0.45f + phase * heroRect.width() * 1.9f;
        float bandW = heroRect.width() * 0.36f;
        int sweepAlpha = (int) (Math.sin(phase * Math.PI) * 34f);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(bandX, heroRect.top, bandX + bandW, heroRect.bottom,
                new int[] { 0x00FFFFFF, StarTokens.alpha(0xFFFFFFFF, sweepAlpha / 255f), 0x00FFFFFF },
                new float[] { 0f, 0.5f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(heroRect, paint);
        paint.setShader(null);
        canvas.restore();
        borderPaint.setColor(StarTokens.alpha(accent.bright, 0.45f));
        canvas.drawRoundRect(heroRect, radius, radius, borderPaint);
        float artRadius = dp(34f);
        float artCx = heroRect.right - dp(46f);
        float artCy = heroRect.centerY() - dp(1f);
        artRect.set(artCx - artRadius, artCy - artRadius, artCx + artRadius, artCy + artRadius);
        paint.setAlpha(255);
        paint.setShader(new RadialGradient(artCx - artRadius * 0.25f, artCy - artRadius * 0.3f, artRadius * 1.5f,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.26f), StarTokens.alpha(accent.bright, 0.13f),
                        StarTokens.alpha(accent.accent, 0.05f) },
                new float[] { 0f, 0.42f, 0.78f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(artCx, artCy, artRadius, paint);
        paint.setShader(null);
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.15f));
        canvas.drawCircle(artCx, artCy, artRadius, borderPaint);

        float ringScale = 1f;
        float angle = phase * 360f;
        canvas.save();
        canvas.rotate(angle, artCx, artCy);
        scratch.set(artCx - dp(34f) * ringScale, artCy - dp(13.5f) * ringScale,
                artCx + dp(34f) * ringScale, artCy + dp(13.5f) * ringScale);
        borderPaint.setColor(StarTokens.alpha(accent.bright, 0.55f));
        canvas.drawOval(scratch, borderPaint);
        canvas.restore();
        canvas.save();
        canvas.rotate(-angle * 0.7f + 44f, artCx, artCy);
        scratch.set(artCx - dp(28.5f) * ringScale, artCy - dp(11f) * ringScale,
                artCx + dp(28.5f) * ringScale, artCy + dp(11f) * ringScale);
        borderPaint.setColor(StarTokens.alpha(StarTokens.AURORA_CYAN, 0.38f));
        canvas.drawOval(scratch, borderPaint);
        canvas.restore();

        String heroIcon = "star";
        if (MenuTabIds.ACCOUNT.equals(tab.id())) heroIcon = "crown";
        else if (MenuTabIds.WORKSHOP.equals(tab.id())) heroIcon = "sparkle";
        else if (MenuTabIds.PREFERENCES.equals(tab.id())) heroIcon = "palette";
        else if (MenuTabIds.TERMS.equals(tab.id())) heroIcon = "book";
        float pulse = 1f + 0.05f * (float) Math.sin(phase * Math.PI * 2f);
        float iconSize = dp(34f) * pulse;
        iconRect.set(artCx - iconSize / 2f, artCy - iconSize / 2f, artCx + iconSize / 2f, artCy + iconSize / 2f);
        StarIcons.draw(canvas, heroIcon, iconRect, 0xFFFFFFFF, iconStroke, iconFill);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.85f));
        canvas.drawCircle(artCx + dp(20f), artCy - dp(22f), dp(2f), paint);

        eyebrowPaint.setTextSize(StarTokens.sp(context, 9.5f));
        heroTitlePaint.setTextSize(StarTokens.sp(context, 20f));
        heroMetaPaint.setTextSize(StarTokens.sp(context, 11f));
        heroStrongPaint.setTextSize(StarTokens.sp(context, 15f));

        float left = heroRect.left + dp(17f);
        float textRight = artRect.left - dp(8f);
        String eyebrow;
        String title;
        String meta;
        int active = 0;
        int total = 0;
        if (MenuTabIds.ACCOUNT.equals(tab.id())) {
            eyebrow = context.getString(R.string.menu_hero_eyebrow_account);
            AccountSnapshot account = controller.account();
            title = account == null ? "" : account.nickname();
            meta = context.getString(R.string.menu_hero_account_meta,
                    account == null ? "—" : account.uid());
        } else if (MenuTabIds.PREFERENCES.equals(tab.id())) {
            eyebrow = context.getString(R.string.menu_hero_eyebrow_preferences);
            title = context.getString(R.string.menu_hero_prefs_title);
            meta = context.getString(R.string.menu_hero_prefs_meta);
        } else if (MenuTabIds.WORKSHOP.equals(tab.id())) {
            eyebrow = context.getString(R.string.menu_hero_eyebrow_workshop);
            title = context.getString(R.string.menu_hero_workshop_title);
            meta = context.getString(R.string.menu_hero_workshop_meta);
        } else if (MenuTabIds.TERMS.equals(tab.id())) {
            eyebrow = context.getString(R.string.menu_hero_eyebrow_terms);
            title = context.getString(R.string.menu_hero_terms_title);
            meta = context.getString(R.string.menu_hero_terms_meta);
        } else {
            eyebrow = context.getString(R.string.menu_hero_eyebrow_gameplay);
            title = controller.profileName();
            if (title == null || title.trim().isEmpty()) title = tab.label();
            active = controller.activeFeatureCount();
            total = controller.totalFeatureCount();
            meta = context.getString(R.string.menu_active_count, active, total);
        }
        float eyebrowTop = heroRect.top + dp(24f);
        canvas.drawText(eyebrow, left, eyebrowTop - eyebrowPaint.ascent(), eyebrowPaint);
        float titleTop = eyebrowTop + dp(16f);
        float maxTitle = Math.max(dp(40f), textRight - left);
        CharSequence titleText = TextUtils.ellipsize(title, heroTitlePaint, maxTitle, TextUtils.TruncateAt.END);
        canvas.drawText(titleText, 0, titleText.length(), left, titleTop - heroTitlePaint.ascent(), heroTitlePaint);
        float metaTop = titleTop + dp(28f);
        if (MenuTabIds.GAMEPLAY.equals(tab.id()) && total > 0) {
            String strong = String.valueOf(active);
            float strongWidth = heroStrongPaint.measureText(strong);
            float strongBaseline = metaTop - heroStrongPaint.ascent();
            canvas.drawText(strong, left, strongBaseline, heroStrongPaint);
            String rest = context.getString(R.string.menu_active_suffix, total);
            CharSequence restText = TextUtils.ellipsize(rest, heroMetaPaint,
                    Math.max(dp(20f), maxTitle - strongWidth - dp(4f)), TextUtils.TruncateAt.END);
            canvas.drawText(restText, 0, restText.length(), left + strongWidth + dp(4f),
                    metaTop - heroMetaPaint.ascent(), heroMetaPaint);
        } else {
            CharSequence metaText = TextUtils.ellipsize(meta, heroMetaPaint, maxTitle, TextUtils.TruncateAt.END);
            canvas.drawText(metaText, 0, metaText.length(), left, metaTop - heroMetaPaint.ascent(), heroMetaPaint);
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
