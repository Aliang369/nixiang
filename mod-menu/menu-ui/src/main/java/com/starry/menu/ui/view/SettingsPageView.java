package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.ViewGroup;

import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

/** Settings tab page: hide the whole menu (restored by shaking) and exit the menu process. */
public final class SettingsPageView extends ViewGroup {
    public interface Listener {
        void onHideRequested();
        void onExitRequested();
    }

    private static final int NONE = 0;
    private static final int HIDE = 1;
    private static final int EXIT = 2;
    private static final int EXIT_COLOR = 0xFFE07E7E;

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint;
    private final TextPaint descPaint;
    private final TextPaint buttonTextPaint;
    private final TextPaint exitTextPaint;
    private final RectF cardRect = new RectF();
    private final RectF iconTile = new RectF();
    private final RectF iconRect = new RectF();
    private final RectF hideRect = new RectF();
    private final RectF exitRect = new RectF();
    private final RectF buttonRect = new RectF();
    private final RectF buttonBorder = new RectF();
    private final String hideTitle;
    private final String exitTitle;
    private final String hideDesc;
    private final String exitDesc;
    private final String hideButton;
    private final String exitButton;
    private StaticLayout hideLayout;
    private StaticLayout exitLayout;
    private int layoutWidth = -1;
    private AccentPalette accent = AccentPalette.CYAN;
    private Listener listener;
    private boolean motionEnabled = true;
    private boolean narrow;
    private float cardWidth;
    private float cardHeight;
    private float contentHeight;
    private float textOffsetX;
    private int pressed = NONE;
    private float pressScale = 1f;

    public SettingsPageView(Context context) {
        super(context);
        this.context = context;
        density = StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        titlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 14f), StarTokens.MEDIUM);
        descPaint = textPaint(StarTokens.alpha(0xFFCECCE4, 0.82f), StarTokens.sp(context, 10.5f), StarTokens.SANS);
        buttonTextPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 11.5f), StarTokens.BOLD);
        exitTextPaint = textPaint(0xFFFFE4E4, StarTokens.sp(context, 11.5f), StarTokens.BOLD);
        borderPaint.setStyle(Paint.Style.STROKE);
        hideTitle = context.getString(R.string.settings_hide_title);
        exitTitle = context.getString(R.string.settings_exit_title);
        hideDesc = context.getString(R.string.settings_hide_desc);
        exitDesc = context.getString(R.string.settings_exit_desc);
        hideButton = context.getString(R.string.settings_hide_button);
        exitButton = context.getString(R.string.settings_exit_button);
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface typeface) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(typeface);
        return p;
    }

    private float dp(float v) { return v * density; }

    public void bind(AccentPalette palette, boolean motion, Listener pageListener) {
        this.accent = palette == null ? AccentPalette.CYAN : palette;
        this.motionEnabled = motion;
        this.listener = pageListener;
        requestLayout();
        invalidate();
    }

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        if (!motion) {
            pressed = NONE;
            pressScale = 1f;
        }
        invalidate();
    }

    private void ensureLayouts(int width) {
        if (layoutWidth == width && hideLayout != null) return;
        layoutWidth = width;
        narrow = cardWidth < dp(360f);
        float innerPad = dp(narrow ? 12f : 14f);
        float buttonW = dp(92f);
        int textWidth;
        if (narrow) {
            textWidth = Math.max(1, (int) (width - innerPad * 2f));
            textOffsetX = innerPad;
        } else {
            textWidth = Math.max(1, (int) (width - innerPad * 2f - dp(38f) - dp(10f) - buttonW - dp(12f)));
            textOffsetX = innerPad + dp(38f) + dp(10f);
        }
        hideLayout = TextLayouts.build(hideDesc, descPaint, textWidth, narrow ? 3 : 2, 1.24f);
        exitLayout = TextLayouts.build(exitDesc, descPaint, textWidth, narrow ? 3 : 2, 1.24f);
    }

    private float textBlockHeight(StaticLayout desc) {
        float titleH = titlePaint.descent() - titlePaint.ascent();
        return titleH + dp(4f) + (desc == null ? 0f : desc.getHeight());
    }

    private float buttonHeight() { return dp(34f); }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (width <= 0) width = getResources().getDisplayMetrics().widthPixels;
        float paddingH = dp(20f);
        cardWidth = Math.min(Math.max(0f, width - paddingH * 2f), dp(480f));
        ensureLayouts((int) cardWidth);
        float innerPad = dp(narrow ? 12f : 14f);
        if (narrow) {
            float topRow = Math.max(dp(32f), titlePaint.descent() - titlePaint.ascent());
            float block = topRow + dp(6f) + Math.max(hideLayout.getHeight(), exitLayout.getHeight());
            cardHeight = innerPad * 2f + block + dp(10f) + buttonHeight();
            textOffsetX = innerPad + dp(32f) + dp(8f);
        } else {
            float block = Math.max(buttonHeight(), Math.max(textBlockHeight(hideLayout), textBlockHeight(exitLayout)));
            cardHeight = Math.max(dp(72f), innerPad * 2f + block);
        }
        contentHeight = cardHeight * 2f + dp(12f);
        setMeasuredDimension(width, (int) Math.ceil(contentHeight + dp(24f) * 2f));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        // No child views: every element is drawn directly on the canvas.
    }

    private void updateRects() {
        int width = getWidth();
        int height = getHeight();
        float left = (width - cardWidth) / 2f;
        float top = Math.max(dp(20f), (height - contentHeight) / 2f);
        float gap = dp(12f);
        float innerPad = dp(narrow ? 12f : 14f);
        float buttonW = narrow ? cardWidth - innerPad * 2f : dp(92f);
        float btnH = buttonHeight();
        // hide card
        cardRect.set(left, top, left + cardWidth, top + cardHeight);
        if (narrow) {
            hideRect.set(left + innerPad, cardRect.bottom - innerPad - btnH, left + cardWidth - innerPad, cardRect.bottom - innerPad);
        } else {
            float bx = left + cardWidth - innerPad - buttonW;
            float by = cardRect.centerY() - btnH / 2f;
            hideRect.set(bx, by, bx + buttonW, by + btnH);
        }
        // exit card
        float top2 = top + cardHeight + gap;
        cardRect.set(left, top2, left + cardWidth, top2 + cardHeight);
        if (narrow) {
            exitRect.set(left + innerPad, cardRect.bottom - innerPad - btnH, left + cardWidth - innerPad, cardRect.bottom - innerPad);
        } else {
            float bx = left + cardWidth - innerPad - buttonW;
            float by = cardRect.centerY() - btnH / 2f;
            exitRect.set(bx, by, bx + buttonW, by + btnH);
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        updateRects();
        drawCard(canvas, 0, hideTitle, hideDesc, hideLayout, hideRect, "eyeOff", accent.accent, accent.bright, true);
        drawCard(canvas, 1, exitTitle, exitDesc, exitLayout, exitRect, "logout", EXIT_COLOR, 0xFFF3B2B2, false);
    }

    private void drawCard(Canvas canvas, int index, String title, String desc, StaticLayout descLayout,
                          RectF buttonRect, String iconKey, int iconColor, int iconBright, boolean primaryButton) {
        int width = getWidth();
        float left = (width - cardWidth) / 2f;
        float top = Math.max(dp(20f), (getHeight() - contentHeight) / 2f) + index * (cardHeight + dp(12f));
        RectF card = new RectF(left, top, left + cardWidth, top + cardHeight);
        float radius = dp(20f);
        paint.setShader(null);
        paint.setAlpha(255);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, index == 0 ? 0.06f : 0.045f));
        canvas.drawRoundRect(card, radius, radius, paint);
        paint.setShader(new LinearGradient(card.left, card.top, card.left, card.top + dp(26f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.07f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(card, radius, radius, paint);
        paint.setShader(null);
        float stroke = dp(1f);
        float inset = stroke / 2f;
        borderPaint.setStrokeWidth(stroke);
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.13f));
        canvas.drawRoundRect(card.left + inset, card.top + inset, card.right - inset, card.bottom - inset,
                radius - inset, radius - inset, borderPaint);

        float innerPad = dp(narrow ? 12f : 14f);
        float tileSize = dp(narrow ? 32f : 38f);
        float tileLeft = card.left + innerPad;
        float tileTop = narrow ? card.top + innerPad : card.centerY() - tileSize / 2f;
        iconTile.set(tileLeft, tileTop, tileLeft + tileSize, tileTop + tileSize);
        paint.setShader(new LinearGradient(iconTile.left, iconTile.top, iconTile.right, iconTile.bottom,
                new int[] { StarTokens.alpha(iconColor, 0.34f), StarTokens.alpha(iconColor, 0.14f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawCircle(iconTile.centerX(), iconTile.centerY(), tileSize / 2f, paint);
        paint.setShader(null);
        borderPaint.setColor(StarTokens.alpha(iconBright, 0.46f));
        canvas.drawCircle(iconTile.centerX(), iconTile.centerY(), tileSize / 2f, borderPaint);
        float iconSize = tileSize * 0.48f;
        iconRect.set(iconTile.centerX() - iconSize / 2f, iconTile.centerY() - iconSize / 2f,
                iconTile.centerX() + iconSize / 2f, iconTile.centerY() + iconSize / 2f);
        StarIcons.draw(canvas, iconKey, iconRect, iconBright, iconStroke, iconFill);

        float tx = card.left + textOffsetX;
        if (narrow) {
            float titleTop = card.top + innerPad + dp(6f);
            canvas.drawText(title, tx, titleTop - titlePaint.ascent(), titlePaint);
            float descTop = titleTop + (titlePaint.descent() - titlePaint.ascent()) + dp(8f);
            if (descLayout != null) {
                canvas.save();
                canvas.translate(card.left + innerPad, descTop);
                descLayout.draw(canvas);
                canvas.restore();
            }
        } else {
            float textTop = card.centerY() - textBlockHeight(descLayout) / 2f;
            canvas.drawText(title, tx, textTop - titlePaint.ascent(), titlePaint);
            float descTop = textTop + (titlePaint.descent() - titlePaint.ascent()) + dp(4f);
            if (descLayout != null) {
                canvas.save();
                canvas.translate(tx, descTop);
                descLayout.draw(canvas);
                canvas.restore();
            }
        }

        int state = primaryButton ? HIDE : EXIT;
        boolean active = pressed == state;
        if (!active) pressScale = 1f;
        canvas.save();
        if (active && motionEnabled) canvas.scale(pressScale, pressScale, buttonRect.centerX(), buttonRect.centerY());
        float btnRadius = dp(13f);
        float bInset = stroke / 2f;
        buttonBorder.set(buttonRect.left + bInset, buttonRect.top + bInset,
                buttonRect.right - bInset, buttonRect.bottom - bInset);
        if (primaryButton) {
            paint.setShader(new LinearGradient(buttonRect.left, buttonRect.top, buttonRect.left, buttonRect.bottom,
                    new int[] { active ? 0xFF7FB4EC : 0xFF6EA6E4, active ? 0xFF4279C0 : 0xFF3A6EB6, 0xFF2B579C },
                    new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(buttonRect, btnRadius, btnRadius, paint);
            paint.setShader(new LinearGradient(buttonRect.left, buttonRect.top, buttonRect.left,
                    buttonRect.top + buttonRect.height() * 0.5f,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.28f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(buttonRect, btnRadius, btnRadius, paint);
            paint.setShader(null);
            borderPaint.setColor(StarTokens.alpha(0xFFC9E6FF, active ? 0.90f : 0.62f));
        } else {
            paint.setShader(null);
            paint.setColor(StarTokens.alpha(0xFF8D3643, active ? 0.46f : 0.30f));
            canvas.drawRoundRect(buttonRect, btnRadius, btnRadius, paint);
            paint.setColor(StarTokens.alpha(0xFFFFFFFF, active ? 0.10f : 0.05f));
            canvas.drawRoundRect(buttonRect, btnRadius, btnRadius, paint);
            borderPaint.setColor(StarTokens.alpha(EXIT_COLOR, active ? 0.80f : 0.46f));
        }
        borderPaint.setStrokeWidth(stroke);
        canvas.drawRoundRect(buttonBorder, btnRadius - bInset, btnRadius - bInset, borderPaint);
        TextPaint tp = primaryButton ? buttonTextPaint : exitTextPaint;
        String label = primaryButton ? hideButton : exitButton;
        float baseline = buttonRect.centerY() - (tp.descent() + tp.ascent()) / 2f;
        float tw = tp.measureText(label);
        canvas.drawText(label, buttonRect.centerX() - tw / 2f, baseline, tp);
        canvas.restore();
    }

    private void trigger(int which) {
        if (listener == null) return;
        if (which == HIDE) listener.onHideRequested();
        else if (which == EXIT) listener.onExitRequested();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        updateRects();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = hitTest(event.getX(), event.getY());
                if (pressed != NONE) {
                    pressScale = motionEnabled ? 0.96f : 1f;
                    invalidate();
                    return true;
                }
                return false;
            case MotionEvent.ACTION_MOVE:
                if (pressed != NONE) {
                    int inside = hitTest(event.getX(), event.getY());
                    if (inside != pressed) {
                        pressed = NONE;
                        pressScale = 1f;
                        invalidate();
                    }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_UP:
                if (pressed != NONE) {
                    int released = pressed;
                    boolean hit = hitTest(event.getX(), event.getY()) == released;
                    pressed = NONE;
                    pressScale = 1f;
                    invalidate();
                    if (hit) {
                        performClick();
                        trigger(released);
                    }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_CANCEL:
                if (pressed != NONE) {
                    pressed = NONE;
                    pressScale = 1f;
                    invalidate();
                    return true;
                }
                return false;
            default:
                return super.onTouchEvent(event);
        }
    }

    private int hitTest(float x, float y) {
        if (!hideRect.isEmpty() && hideRect.contains(x, y)) return HIDE;
        if (!exitRect.isEmpty() && exitRect.contains(x, y)) return EXIT;
        return NONE;
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }
}
