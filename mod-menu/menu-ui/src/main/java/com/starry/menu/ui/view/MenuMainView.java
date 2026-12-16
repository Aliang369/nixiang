package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.ViewGroup;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ConnectionState;
import com.starry.menu.model.MenuTab;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

public final class MenuMainView extends ViewGroup {
    public interface Listener {
        void onCloseRequested();
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint kickerPaint;
    private final TextPaint titlePaint;
    private final TextPaint subtitlePaint;
    private final TextPaint chipPaint;
    private final TextPaint notePaint;
    private final RectF closeRect = new RectF();
    private final RectF closeTouch = new RectF();
    private final RectF iconRect = new RectF();
    private final MenuContentView contentView;
    private MenuController controller;
    private MenuTab tab;
    private AccentPalette accent = AccentPalette.VIOLET;
    private boolean motionEnabled = true;
    private boolean shortMode;
    private boolean closePressed;
    private float closePressScale = 1f;
    private int headerHeight;
    private int footerHeight;
    private Listener listener;

    public MenuMainView(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        setWillNotDraw(false);
        kickerPaint = textPaint(StarTokens.alpha(0xFFDDD6FE, 0.62f), StarTokens.sp(context, 8.5f), StarTokens.MEDIUM);
        kickerPaint.setLetterSpacing(0.18f);
        titlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 22f), StarTokens.BOLD);
        subtitlePaint = textPaint(StarTokens.INK_2, StarTokens.sp(context, 11.5f), StarTokens.SANS);
        chipPaint = textPaint(StarTokens.alpha(0xFFDDD6FE, 0.8f), StarTokens.sp(context, 9.5f), StarTokens.MEDIUM);
        notePaint = textPaint(StarTokens.alpha(StarTokens.INK_2, 0.7f), StarTokens.sp(context, 9.5f), StarTokens.SANS);
        borderPaint.setStyle(Paint.Style.STROKE);
        contentView = new MenuContentView(context);
        addView(contentView);
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface tf) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(tf);
        return p;
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void bind(MenuController menuController, MenuTab menuTab, AccentPalette palette,
                     boolean motion, FeatureCardView.Host host) {
        this.controller = menuController;
        this.tab = menuTab;
        this.accent = palette;
        this.motionEnabled = motion;
        contentView.bind(menuController, menuTab, palette, motion, host);
        requestLayout();
        invalidate();
    }

    public void setTab(MenuTab menuTab, AccentPalette palette, boolean motion, FeatureCardView.Host host) {
        bind(controller, menuTab, palette, motion, host);
    }

    public void refresh() {
        contentView.refresh();
        invalidate();
    }

    public void refreshCard(String itemId) {
        contentView.refreshCard(itemId);
    }

    public void refreshNotice() {
        contentView.requestLayout();
        contentView.invalidate();
        invalidate();
    }

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        contentView.setMotionEnabled(motion);
        invalidate();
    }

    public void setShortMode(boolean value) {
        if (shortMode == value) return;
        shortMode = value;
        requestLayout();
        invalidate();
    }

    public void ensureCardVisible(FeatureCardView card) {
        contentView.ensureCardVisible(card);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        headerHeight = (int) dp(shortMode ? 56f : 80f);
        footerHeight = shortMode ? 0 : (int) dp(36f);
        int contentHeight = Math.max(0, height - headerHeight - footerHeight);
        contentView.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(contentHeight, MeasureSpec.EXACTLY));
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = getWidth();
        int height = getHeight();
        contentView.layout(0, headerHeight, width, height - footerHeight);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int width = getWidth();
        int height = getHeight();
        // header
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, width, 0f,
                new int[] { StarTokens.alpha(0xFF16163C, 0.42f), StarTokens.alpha(0xFF0A0A21, 0.2f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRect(0f, 0f, width, headerHeight, paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.08f));
        canvas.drawRect(0f, headerHeight - dp(1f), width, headerHeight, paint);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.08f));
        canvas.drawRect(0f, 0f, width, dp(1f), paint);

        if (tab != null) {
            float left = dp(20f);
            float top = dp(shortMode ? 9f : 19f);
            String kicker = tab.kicker() == null ? "" : tab.kicker();
            canvas.drawText(kicker, left, top - kickerPaint.ascent(), kickerPaint);
            float titleTop = top + dp(shortMode ? 11f : 13f);
            titlePaint.setTextSize(StarTokens.sp(context, shortMode ? 19f : 22f));
            float maxTitle = width - left - dp(shortMode ? 60f : 72f);
            titlePaint.setAlpha(255); titlePaint.setShader(new LinearGradient(left, 0f, left + dp(190f), 0f,
                    new int[] { 0xFFFFFFFF, 0xFFDDD6FE, 0xFFBAE6FD, 0xFFFFFFFF },
                    new float[] { 0.22f, 0.48f, 0.76f, 1f }, Shader.TileMode.CLAMP));
            CharSequence title = TextUtils.ellipsize(tab.label(), titlePaint, maxTitle, TextUtils.TruncateAt.END);
            canvas.drawText(title, 0, title.length(), left, titleTop - titlePaint.ascent(), titlePaint);
            titlePaint.setShader(null);
            if (!shortMode) {
                String subtitle = tab.subtitle() == null || tab.subtitle().isEmpty() ? tab.desc() : tab.subtitle();
                CharSequence sub = TextUtils.ellipsize(subtitle, subtitlePaint, maxTitle, TextUtils.TruncateAt.END);
                canvas.drawText(sub, 0, sub.length(), left, titleTop + dp(24f) - subtitlePaint.ascent(), subtitlePaint);
            }
        }

        // close button
        float closeSize = dp(shortMode ? 36f : 40f);
        float closeLeft = width - dp(shortMode ? 12f : 20f) - closeSize;
        float closeTop = headerHeight / 2f - closeSize / 2f;
        closeRect.set(closeLeft, closeTop, closeLeft + closeSize, closeTop + closeSize);
        closeTouch.set(closeLeft - dp(4f), closeTop - dp(4f), closeLeft + closeSize + dp(4f), closeTop + closeSize + dp(4f));
        canvas.save();
        canvas.scale(closePressScale, closePressScale, closeRect.centerX(), closeRect.centerY());
        float radius = dp(14f);
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, closeRect.top, 0f, closeRect.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, closePressed ? 0.16f : 0.08f),
                        StarTokens.alpha(0xFFFFFFFF, closePressed ? 0.10f : 0.05f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(closeRect, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.16f));
        canvas.drawRoundRect(closeRect, radius, radius, borderPaint);
        float closeInset = dp(shortMode ? 10.5f : 11.5f);
        iconRect.set(closeRect.left + closeInset, closeRect.top + closeInset,
                closeRect.right - closeInset, closeRect.bottom - closeInset);
        StarIcons.draw(canvas, "close", iconRect, StarTokens.INK_2, iconStroke, iconFill);
        canvas.restore();

        // footer
        if (!shortMode && controller != null) {
            float footTop = height - footerHeight;
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, footTop, width, footTop,
                    new int[] { StarTokens.alpha(0xFF10102C, 0.36f), StarTokens.alpha(0xFF0A0A21, 0.22f) },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRect(0f, footTop, width, height, paint);
            paint.setShader(null);
            paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.075f));
            canvas.drawRect(0f, footTop, width, footTop + dp(1f), paint);
            AccountSnapshot account = controller.account();
            String label = account == null ? "" : account.connectionLabel();
            ConnectionState state = account == null ? ConnectionState.DISCONNECTED : account.connectionState();
            int dotColor = StarTokens.BRAND_SOFT;
            if (state == ConnectionState.CONNECTED) dotColor = StarTokens.OK;
            else if (state == ConnectionState.CONNECTING) dotColor = StarTokens.WARN;
            else if (state == ConnectionState.UNAVAILABLE) dotColor = StarTokens.DANGER;
            float cy = footTop + footerHeight / 2f;
            paint.setColor(StarTokens.alpha(dotColor, 0.9f));
            canvas.drawCircle(dp(22f), cy, dp(2f), paint);
            chipPaint.setColor(state == ConnectionState.CONNECTED ? StarTokens.alpha(0xFFBEF3D4, 0.92f)
                    : StarTokens.alpha(0xFFDDD6FE, 0.8f));
            canvas.drawText(label, dp(29f), cy - (chipPaint.descent() + chipPaint.ascent()) / 2f, chipPaint);
            String note = controller.manifest().subtitle();
            if (note == null || note.isEmpty()) note = context.getString(R.string.menu_footer_default);
            float chipWidth = chipPaint.measureText(label);
            float maxNote = width - dp(20f) - dp(29f) - chipWidth - dp(16f);
            CharSequence noteText = TextUtils.ellipsize(note, notePaint, Math.max(0f, maxNote), TextUtils.TruncateAt.END);
            float noteWidth = notePaint.measureText(noteText, 0, noteText.length());
            canvas.drawText(noteText, 0, noteText.length(), width - dp(20f) - noteWidth,
                    cy - (notePaint.descent() + notePaint.ascent()) / 2f, notePaint);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                if (closeTouch.contains(event.getX(), event.getY())) {
                    closePressed = true;
                    closePressScale = motionEnabled ? 0.93f : 1f;
                    invalidate();
                    return true;
                }
                break;
            case MotionEvent.ACTION_MOVE:
                if (closePressed) {
                    boolean inside = closeTouch.contains(event.getX(), event.getY());
                    if (!inside) { closePressed = false; closePressScale = 1f; invalidate(); }
                    return true;
                }
                break;
            case MotionEvent.ACTION_UP:
                if (closePressed) {
                    closePressed = false;
                    closePressScale = 1f;
                    invalidate();
                    if (closeTouch.contains(event.getX(), event.getY())) {
                        performClick();
                        if (listener != null) listener.onCloseRequested();
                    }
                    return true;
                }
                break;
            case MotionEvent.ACTION_CANCEL:
                if (closePressed) {
                    closePressed = false;
                    closePressScale = 1f;
                    invalidate();
                    return true;
                }
                break;
            default:
                break;
        }
        return super.onTouchEvent(event);
    }
}
