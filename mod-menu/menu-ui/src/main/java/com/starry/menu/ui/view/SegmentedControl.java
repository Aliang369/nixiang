package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.MenuOption;
import com.starry.menu.ui.theme.StarTokens;

import java.util.ArrayList;
import java.util.List;

public final class SegmentedControl extends View {
    public interface Listener {
        void onSelected(SegmentedControl view, String value);
    }

    private final List<MenuOption> options = new ArrayList<MenuOption>();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint border = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint textPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final RectF track = new RectF();
    private final RectF pill = new RectF();
    private final float density;
    private int selectedIndex;
    private float displayIndex;
    private boolean interactive = true;
    private boolean busy;
    private boolean motionEnabled = true;
    private int accent = StarTokens.BRAND;
    private int bright = StarTokens.BRAND_SOFT;
    private int glow = 0x578B5CF6;
    private int soft = 0x338B5CF6;
    private Listener listener;
    private ValueAnimator animator;

    public SegmentedControl(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        border.setStyle(Paint.Style.STROKE);
        border.setStrokeWidth(dp(1f));
        textPaint.setTypeface(StarTokens.MEDIUM);
        textPaint.setTextSize(StarTokens.sp(context, 11.5f));
        setFocusable(true);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void setOptions(List<MenuOption> list, String selectedValue) {
        options.clear();
        options.addAll(list);
        selectedIndex = indexOf(selectedValue);
        if (selectedIndex < 0) selectedIndex = 0;
        displayIndex = selectedIndex;
        requestLayout();
        invalidate();
    }

    public void setSelected(String value, boolean animate) {
        int index = indexOf(value);
        if (index < 0) return;
        selectedIndex = index;
        if (!animate || !motionEnabled) {
            if (animator != null) { animator.cancel(); animator = null; }
            displayIndex = index;
            invalidate();
            return;
        }
        if (animator != null) animator.cancel();
        animator = ValueAnimator.ofFloat(displayIndex, index);
        animator.setDuration(220L);
        animator.setInterpolator(new DecelerateInterpolator(1.6f));
        animator.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                displayIndex = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        animator.start();
    }

    public void setAccent(int accentColor, int brightColor, int glowColor, int softColor) {
        this.accent = accentColor;
        this.bright = brightColor;
        this.glow = glowColor;
        this.soft = softColor;
        invalidate();
    }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (!value) {
            if (animator != null) { animator.cancel(); animator = null; }
            displayIndex = selectedIndex;
            invalidate();
        }
    }

    public void setBusy(boolean value) {
        busy = value;
        invalidate();
    }

    public void setInteractive(boolean value) {
        interactive = value;
        setEnabled(value);
        setAlpha(value ? 1f : 0.55f);
        invalidate();
    }

    private int indexOf(String value) {
        for (int i = 0; i < options.size(); i++) {
            if (options.get(i).value().equals(value)) return i;
        }
        return -1;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = resolveSize((int) dp(220f), widthMeasureSpec);
        int height = resolveSize((int) dp(44f), heightMeasureSpec);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (options.isEmpty()) return;
        track.set(0f, dp(1f), getWidth(), getHeight() - dp(1f));
        float radius = dp(14f);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFF07091D, 0.35f));
        canvas.drawRoundRect(track, radius, radius, paint);
        border.setColor(StarTokens.alpha(0xFFFFFFFF, 0.075f));
        canvas.drawRoundRect(track, radius, radius, border);

        float pad = dp(3f);
        float segWidth = (track.width() - pad * 2f) / options.size();
        float pillLeft = track.left + pad + segWidth * displayIndex;
        pill.set(pillLeft, track.top + pad, pillLeft + segWidth, track.bottom - pad);
        float pillRadius = dp(11f);
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, pill.top, 0f, pill.bottom,
                new int[] { StarTokens.mix(soft, bright, 0.25f), StarTokens.alpha(accent, 0.16f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(pill, pillRadius, pillRadius, paint);
        paint.setShader(null);
        border.setColor(StarTokens.alpha(bright, 0.25f));
        canvas.drawRoundRect(pill, pillRadius, pillRadius, border);

        float textY = track.centerY() - (textPaint.descent() + textPaint.ascent()) / 2f;
        for (int i = 0; i < options.size(); i++) {
            float left = track.left + pad + segWidth * i;
            boolean selected = i == selectedIndex;
            textPaint.setColor(selected ? 0xFFFFFFFF : StarTokens.INK_2);
            CharSequence label = TextUtils.ellipsize(options.get(i).label(), textPaint,
                    Math.max(1f, segWidth - dp(8f)), TextUtils.TruncateAt.END);
            float tx = left + (segWidth - textPaint.measureText(label, 0, label.length())) / 2f;
            canvas.drawText(label, 0, label.length(), tx, textY, textPaint);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (options.isEmpty() || !interactive || busy) return false;
        if (event.getActionMasked() == MotionEvent.ACTION_UP) {
            float pad = dp(3f);
            float segWidth = (track.width() - pad * 2f) / options.size();
            if (segWidth > 0) {
                int index = (int) ((event.getX() - track.left - pad) / segWidth);
                if (index >= 0 && index < options.size() && index != selectedIndex) {
                    performClick();
                    if (listener != null) listener.onSelected(this, options.get(index).value());
                    return true;
                }
            }
        }
        return event.getActionMasked() == MotionEvent.ACTION_DOWN || super.onTouchEvent(event);
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.RadioGroup");
        info.setEnabled(interactive && !busy);
        if (selectedIndex >= 0 && selectedIndex < options.size()) {
            info.setContentDescription(options.get(selectedIndex).label());
        }
    }
}
