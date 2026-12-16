package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.MenuTab;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

public final class SideTabView extends View {
    public interface Listener {
        void onTabSelected(MenuTab tab);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint labelPaint;
    private final TextPaint descPaint;
    private final RectF rect = new RectF();
    private final RectF tile = new RectF();
    private final RectF iconRect = new RectF();
    private final RectF indicator = new RectF();
    private final Path clipPath = new Path();
    private final float density;
    private final MenuTab tab;
    private final AccentPalette accent;
    private boolean selected;
    private boolean compact;
    private boolean motionEnabled = true;
    private float selectedT;
    private float sweep = 0f;
    private float press = 0f;
    private ValueAnimator selectAnim;
    private ValueAnimator sweepAnim;
    private Listener listener;

    public SideTabView(Context context, MenuTab tab, AccentPalette accent) {
        super(context);
        this.tab = tab;
        this.accent = accent;
        density = context.getResources().getDisplayMetrics().density;
        labelPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        labelPaint.setTextSize(StarTokens.sp(context, 12.5f));
        labelPaint.setTypeface(StarTokens.MEDIUM);
        descPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        descPaint.setTextSize(StarTokens.sp(context, 9.5f));
        descPaint.setTypeface(StarTokens.SANS);
        descPaint.setColor(StarTokens.alpha(StarTokens.INK_2, 0.78f));
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
        setClickable(true);
        setFocusable(true);
        setContentDescription(tab.label());
    }

    private float dp(float v) { return v * density; }

    public MenuTab tab() { return tab; }
    public void setListener(Listener value) { this.listener = value; }
    public void setCompact(boolean value) {
        if (compact != value) { compact = value; requestLayout(); invalidate(); }
    }
    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (!value) {
            if (selectAnim != null) { selectAnim.cancel(); selectAnim = null; }
            if (sweepAnim != null) { sweepAnim.cancel(); sweepAnim = null; }
            selectedT = selected ? 1f : 0f;
            sweep = 0f;
            press = 0f;
        }
        invalidate();
    }

    public void setSelected(boolean value, boolean animate) {
        if (selected == value) {
            if (!animate) { selectedT = value ? 1f : 0f; invalidate(); }
            return;
        }
        selected = value;
        float target = value ? 1f : 0f;
        if (!animate || !motionEnabled) {
            if (selectAnim != null) { selectAnim.cancel(); selectAnim = null; }
            selectedT = target;
        } else {
            if (selectAnim != null) selectAnim.cancel();
            selectAnim = ValueAnimator.ofFloat(selectedT, target);
            selectAnim.setDuration(240L);
            selectAnim.setInterpolator(new DecelerateInterpolator(1.6f));
            selectAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator animation) {
                    selectedT = (Float) animation.getAnimatedValue();
                    invalidate();
                }
            });
            selectAnim.start();
        }
        setSelected(value);
        invalidate();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        if (selectAnim != null) { selectAnim.cancel(); selectAnim = null; }
        if (sweepAnim != null) { sweepAnim.cancel(); sweepAnim = null; }
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = resolveSize((int) dp(62f), heightMeasureSpec);
        setMeasuredDimension(width, Math.max(height, (int) dp(56f)));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float width = getWidth();
        float height = getHeight();
        float radius = dp(compact ? 16f : 19f);
        float offset = selectedT * dp(3f);
        rect.set(offset, 0f, width - dp(1f) + offset, height);
        canvas.save();
        clipPath.reset();
        clipPath.addRoundRect(rect, radius, radius, Path.Direction.CW);

        if (selectedT > 0.01f) {
            StarPaint.drawGlow(canvas, rect, radius, accent.accent, selectedT, glowPaint);
        }
        paint.setShader(null);
        if (selectedT > 0.01f) {
            paint.setAlpha(255); paint.setShader(new LinearGradient(rect.left, rect.top, rect.right, rect.top,
                    new int[] { accent.soft, StarTokens.alpha(0xFFFFFFFF, 0.055f), accent.soft },
                    new float[] { 0f, 0.52f, 1f }, Shader.TileMode.CLAMP));
            paint.setAlpha((int) (255 * Math.max(0.0f, Math.min(1f, selectedT))));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            paint.setAlpha(255);
        }
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.055f + 0.03f * selectedT));
        canvas.drawRoundRect(rect, radius, radius, paint);
        borderPaint.setColor(selectedT > 0.01f
                ? StarTokens.mix(StarTokens.alpha(0xFFFFFFFF, 0.09f), accent.glow, selectedT)
                : StarTokens.alpha(0xFFFFFFFF, 0.09f));
        canvas.drawRoundRect(rect, radius, radius, borderPaint);

        if (selectedT > 0.01f) {
            float indW = dp(2.5f);
            indicator.set(rect.left, height * 0.12f, rect.left + indW, height * 0.88f);
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, indicator.top, 0f, indicator.bottom,
                    new int[] { accent.bright, accent.accent }, null, Shader.TileMode.CLAMP));
            paint.setAlpha((int) (255 * selectedT));
            canvas.drawRoundRect(indicator, indW / 2f, indW / 2f, paint);
            paint.setShader(null);
            paint.setAlpha(255);
        }

        float tileSize = dp(37f);
        float tileLeft;
        float tileTop;
        if (compact) {
            tileLeft = (width - tileSize) / 2f;
            tileTop = dp(8f);
        } else {
            tileLeft = rect.left + dp(8f);
            tileTop = (height - tileSize) / 2f;
        }
        tile.set(tileLeft, tileTop, tileLeft + tileSize, tileTop + tileSize);
        float tileRadius = dp(14f);
        if (selectedT > 0.01f) {
            paint.setAlpha(255); paint.setShader(new LinearGradient(tile.left, tile.top, tile.right, tile.bottom,
                    new int[] { accent.bright, accent.accent }, null, Shader.TileMode.CLAMP));
            paint.setAlpha((int) (255 * Math.max(0f, selectedT)));
            canvas.drawRoundRect(tile, tileRadius, tileRadius, paint);
            paint.setShader(null);
            paint.setAlpha(255);
        }
        paint.setAlpha(255); paint.setShader(new LinearGradient(tile.left, tile.top, tile.right, tile.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.13f), StarTokens.alpha(0xFFFFFFFF, 0.045f) },
                null, Shader.TileMode.CLAMP));
        paint.setAlpha((int) (255 * (1f - selectedT)));
        canvas.drawRoundRect(tile, tileRadius, tileRadius, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        borderPaint.setColor(StarTokens.mix(StarTokens.alpha(0xFFFFFFFF, 0.12f), accent.glow, selectedT));
        canvas.drawRoundRect(tile, tileRadius, tileRadius, borderPaint);
        iconRect.set(tile.left + dp(9f), tile.top + dp(9f), tile.right - dp(9f), tile.bottom - dp(9f));
        int iconColor = StarTokens.mix(accent.bright, 0xFFFFFFFF, selectedT);
        StarIcons.draw(canvas, tab.iconKey(), iconRect, iconColor, iconStroke, iconFill);

        if (compact) {
            labelPaint.setColor(StarTokens.mix(StarTokens.INK_2, 0xFFFFFFFF, selectedT));
            labelPaint.setTextAlign(Paint.Align.CENTER);
            float labelY = tile.bottom + dp(15f) - labelPaint.ascent() * 0.72f;
            CharSequence label = TextUtils.ellipsize(tab.label(), labelPaint, width - dp(10f), TextUtils.TruncateAt.END);
            canvas.drawText(label, 0, label.length(), width / 2f, labelY, labelPaint);
            labelPaint.setTextAlign(Paint.Align.LEFT);
        } else {
            float tx = tile.right + dp(10f);
            float maxText = rect.right - tx - dp(8f);
            labelPaint.setColor(StarTokens.mix(StarTokens.INK_2, 0xFFFFFFFF, selectedT));
            float labelTop = height / 2f - dp(14f);
            CharSequence label = TextUtils.ellipsize(tab.label(), labelPaint, maxText, TextUtils.TruncateAt.END);
            canvas.drawText(label, 0, label.length(), tx, labelTop - labelPaint.ascent(), labelPaint);
            if (tab.desc() != null && !tab.desc().isEmpty()) {
                CharSequence desc = TextUtils.ellipsize(tab.desc(), descPaint, maxText, TextUtils.TruncateAt.END);
                canvas.drawText(desc, 0, desc.length(), tx, labelTop + dp(17f) - descPaint.ascent(), descPaint);
            }
        }

        if (sweep > 0f && sweep < 1f) {
            canvas.clipPath(clipPath);
            float bandX = -width * 0.85f + sweep * width * 1.7f;
            paint.setAlpha(255); paint.setShader(new LinearGradient(bandX, 0f, bandX + width * 0.45f, height,
                    new int[] { 0x00FFFFFF, StarTokens.alpha(0xFFFFFFFF, 0.13f), 0x00FFFFFF },
                    new float[] { 0f, 0.5f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRect(rect, paint);
            paint.setShader(null);
        }
        canvas.restore();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!isEnabled()) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                press = 1f;
                startSweep();
                invalidate();
                return true;
            case MotionEvent.ACTION_UP:
                press = 0f;
                invalidate();
                performClick();
                return true;
            case MotionEvent.ACTION_CANCEL:
                press = 0f;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private void startSweep() {
        if (!motionEnabled) return;
        if (sweepAnim != null) sweepAnim.cancel();
        sweepAnim = ValueAnimator.ofFloat(0f, 1f);
        sweepAnim.setDuration(620L);
        sweepAnim.setInterpolator(new DecelerateInterpolator(1.4f));
        sweepAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                sweep = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        sweepAnim.start();
    }

    @Override
    public boolean performClick() {
        super.performClick();
        if (listener != null) listener.onTabSelected(tab);
        return true;
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.TabWidget");
        info.setSelected(selected);
        info.setContentDescription(tab.label());
    }
}
