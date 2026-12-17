package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;

import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.ui.theme.StarTokens;

public final class GlassSlider extends View {
    private static final float TRACK_INSET = 12f;
    private static final float THUMB_INSET = 18f;

    public interface Listener {
        void onValueChanging(GlassSlider view, double value);
        void onValueCommitted(GlassSlider view, double value);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF track = new RectF();
    private final float density;
    private MenuItem item;
    private double value;
    private double startValue;
    private boolean interactive = true;
    private boolean busy;
    private int accent = StarTokens.BRAND;
    private int bright = StarTokens.BRAND_SOFT;
    private Listener listener;
    private boolean dragging;

    public GlassSlider(Context context) {
        super(context);
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setFocusable(true);
    }

    private float dp(float v) { return v * density; }

    public void bind(MenuItem menuItem) {
        this.item = menuItem;
        invalidate();
    }

    public void setListener(Listener value) { this.listener = value; }

    public void setAccent(int accentColor, int brightColor) {
        this.accent = accentColor;
        this.bright = brightColor;
        invalidate();
    }

    public void setValue(double newValue, boolean animate) {
        if (item == null) return;
        double clamped = MenuStateMachine.clampSlider(item, newValue);
        if (!dragging) {
            value = clamped;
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

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = resolveSize((int) dp(200f), widthMeasureSpec);
        int height = resolveSize((int) dp(44f), heightMeasureSpec);
        setMeasuredDimension(width, height);
    }

    private float progress() {
        if (item == null) return 0f;
        double span = item.max() - item.min();
        if (span <= 0) return 0f;
        return (float) Math.max(0d, Math.min(1d, (value - item.min()) / span));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (item == null) return;
        float left = dp(TRACK_INSET);
        float right = getWidth() - dp(TRACK_INSET);
        float cy = getHeight() / 2f;
        float trackH = dp(8f);
        float top = cy - trackH / 2f;
        track.set(left, top, right, top + trackH);
        float radius = trackH / 2f;

        paint.setStyle(Paint.Style.FILL);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.105f));
        canvas.drawRoundRect(track, radius, radius, paint);

        float p = progress();
        float fillRight = left + (right - left) * p;
        if (fillRight > left + 0.5f) {
            paint.setAlpha(255); paint.setShader(new LinearGradient(left, 0f, right, 0f,
                    new int[] { StarTokens.BRAND_DEEP, accent, bright },
                    new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(left, top, fillRight, top + trackH, radius, radius, paint);
            paint.setShader(null);
        }

        float thumbLeft = Math.min(dp(THUMB_INSET), getWidth() / 2f);
        float thumbRight = Math.max(thumbLeft, getWidth() - dp(THUMB_INSET));
        float cx = thumbLeft + (thumbRight - thumbLeft) * p;
        float thumbRadius = dp(12f);
        paint.setColor(StarTokens.alpha(accent, 0.16f));
        canvas.drawCircle(cx, cy, thumbRadius + dp(4f), paint);
        paint.setAlpha(255); paint.setShader(new RadialGradient(cx - thumbRadius * 0.3f, cy - thumbRadius * 0.35f, thumbRadius * 1.5f,
                new int[] { 0xFFFFFFFF, 0xFFF0ECFF, 0xFFCAB8FF, accent },
                new float[] { 0f, 0.38f, 0.72f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, thumbRadius, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(dp(1f));
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.62f));
        canvas.drawCircle(cx, cy, thumbRadius, paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.9f));
        canvas.drawCircle(cx - thumbRadius * 0.28f, cy - thumbRadius * 0.32f, thumbRadius * 0.22f, paint);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (item == null || !interactive || busy) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
                dragging = true;
                startValue = value;
                updateFromX(event.getX());
                return true;
            case MotionEvent.ACTION_MOVE:
                if (dragging) updateFromX(event.getX());
                return true;
            case MotionEvent.ACTION_UP:
                if (dragging) {
                    updateFromX(event.getX());
                    dragging = false;
                    double committed = value;
                    if (Math.abs(committed - startValue) > 0.0001d && listener != null) {
                        listener.onValueCommitted(this, committed);
                    }
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
                dragging = false;
                value = startValue;
                if (listener != null) listener.onValueChanging(this, value);
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private void updateFromX(float x) {
        float left = Math.min(dp(THUMB_INSET), getWidth() / 2f);
        float right = Math.max(left, getWidth() - dp(THUMB_INSET));
        float t = (x - left) / Math.max(1f, right - left);
        t = Math.max(0f, Math.min(1f, t));
        double raw = item.min() + t * (item.max() - item.min());
        value = MenuStateMachine.clampSlider(item, raw);
        if (listener != null) listener.onValueChanging(this, value);
        invalidate();
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.SeekBar");
        info.setEnabled(interactive && !busy);
        if (item != null) {
            info.setContentDescription(item.label());
            info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(
                    AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT,
                    (float) item.min(), (float) item.max(), (float) value));
        }
    }
}
