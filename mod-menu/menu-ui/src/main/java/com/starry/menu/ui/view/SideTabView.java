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

/** Sidebar tab: icon and label side by side, no icon tile, no left indicator bar. */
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
    private final RectF rect = new RectF();
    private final RectF iconRect = new RectF();
    private final Path clipPath = new Path();
    private final float density;
    private final MenuTab tab;
    private final AccentPalette accent;
    private boolean selected;
    private boolean motionEnabled = true;
    private float selectedT;
    private float sweep = 0f;
    private int tabHeightPx;
    private ValueAnimator selectAnim;
    private ValueAnimator sweepAnim;
    private Listener listener;

    public SideTabView(Context context, MenuTab tab, AccentPalette accent) {
        super(context);
        this.tab = tab;
        this.accent = accent;
        density = context.getResources().getDisplayMetrics().density;
        tabHeightPx = (int) dp(52f);
        labelPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        labelPaint.setTextSize(StarTokens.sp(context, 13f));
        labelPaint.setTypeface(StarTokens.MEDIUM);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
        setClickable(true);
        setFocusable(true);
        setContentDescription(tab.label());
    }

    private float dp(float v) { return v * density; }

    public MenuTab tab() { return tab; }
    public void setListener(Listener value) { this.listener = value; }

    public void setTabHeight(int px) {
        if (tabHeightPx != px) { tabHeightPx = px; requestLayout(); }
    }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (!value) {
            if (selectAnim != null) { selectAnim.cancel(); selectAnim = null; }
            if (sweepAnim != null) { sweepAnim.cancel(); sweepAnim = null; }
            selectedT = selected ? 1f : 0f;
            sweep = 0f;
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
            selectAnim.setDuration(220L);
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
        int height = resolveSize(tabHeightPx, heightMeasureSpec);
        setMeasuredDimension(width, Math.max(height, (int) dp(40f)));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float width = getWidth();
        float height = getHeight();
        if (width <= 0 || height <= 0) return;
        float radius = Math.min(dp(16f), height * 0.34f);
        rect.set(0f, 0f, width, height);
        canvas.save();
        clipPath.reset();
        clipPath.addRoundRect(rect, radius, radius, Path.Direction.CW);

        if (selectedT > 0.01f) {
            StarPaint.drawGlow(canvas, rect, radius, accent.accent, selectedT, glowPaint);
        }
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.055f + 0.025f * selectedT));
        canvas.drawRoundRect(rect, radius, radius, paint);
        if (selectedT > 0.01f) {
            paint.setAlpha(255);
            paint.setShader(new LinearGradient(rect.left, rect.top, rect.right, rect.top,
                    new int[] { accent.soft, StarTokens.alpha(0xFFFFFFFF, 0.055f), accent.soft },
                    new float[] { 0f, 0.52f, 1f }, Shader.TileMode.CLAMP));
            paint.setAlpha(Math.round(255f * Math.max(0f, Math.min(1f, selectedT))));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            paint.setAlpha(255);
        }
        borderPaint.setColor(selectedT > 0.01f
                ? StarTokens.mix(StarTokens.alpha(0xFFFFFFFF, 0.09f), accent.glow, selectedT)
                : StarTokens.alpha(0xFFFFFFFF, 0.09f));
        canvas.drawRoundRect(rect, radius, radius, borderPaint);

        float iconSize = dp(22f);
        float iconLeft = dp(12f);
        float iconTop = (height - iconSize) / 2f;
        iconRect.set(iconLeft, iconTop, iconLeft + iconSize, iconTop + iconSize);
        int iconColor = StarTokens.mix(accent.bright, 0xFFFFFFFF, selectedT);
        StarIcons.draw(canvas, tab.iconKey(), iconRect, iconColor, iconStroke, iconFill);

        float tx = iconLeft + iconSize + dp(10f);
        float maxText = Math.max(dp(16f), rect.right - tx - dp(8f));
        labelPaint.setColor(StarTokens.mix(StarTokens.INK_2, 0xFFFFFFFF, selectedT));
        CharSequence label = TextUtils.ellipsize(tab.label(), labelPaint, maxText, TextUtils.TruncateAt.END);
        float baseline = height / 2f - (labelPaint.ascent() + labelPaint.descent()) / 2f;
        canvas.drawText(label, 0, label.length(), tx, baseline, labelPaint);

        if (sweep > 0f && sweep < 1f) {
            canvas.clipPath(clipPath);
            float bandX = -width * 0.85f + sweep * width * 1.7f;
            paint.setAlpha(255);
            paint.setShader(new LinearGradient(bandX, 0f, bandX + width * 0.45f, height,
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
                startSweep();
                return true;
            case MotionEvent.ACTION_UP:
                if (event.getX() >= 0 && event.getX() <= getWidth()
                        && event.getY() >= 0 && event.getY() <= getHeight()) {
                    performClick();
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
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
