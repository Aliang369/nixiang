package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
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
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.ui.theme.StarTokens;

public final class GlassSwitch extends View {
    public interface Listener {
        void onToggle(GlassSwitch view);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF track = new RectF();
    private final float density;
    private boolean checked;
    private boolean busy;
    private boolean interactive = true;
    private boolean motionEnabled = true;
    private float progress;
    private float press;
    private float pulse;
    private int accent = StarTokens.BRAND;
    private int bright = StarTokens.BRAND_SOFT;
    private ValueAnimator progressAnim;
    private ValueAnimator pulseAnim;
    private Listener listener;
    private boolean downInside;

    public GlassSwitch(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
        setClickable(true);
        setFocusable(true);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }
    public void setAccent(int accentColor, int brightColor) {
        this.accent = accentColor;
        this.bright = brightColor;
        invalidate();
    }
    public void setMotionEnabled(boolean value) {
        this.motionEnabled = value;
        if (!value) {
            cancelAnimations();
            progress = checked ? 1f : 0f;
            press = 0f;
            pulse = 0f;
        }
        invalidate();
    }

    public void setChecked(boolean value, boolean animate) {
        boolean changed = checked != value;
        checked = value;
        float target = value ? 1f : 0f;
        if (!animate || !motionEnabled || !changed) {
            cancelProgress();
            progress = target;
        } else {
            cancelProgress();
            progressAnim = ValueAnimator.ofFloat(progress, target);
            progressAnim.setDuration(240L);
            progressAnim.setInterpolator(new DecelerateInterpolator(1.6f));
            progressAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator animation) {
                    progress = (Float) animation.getAnimatedValue();
                    invalidate();
                }
            });
            progressAnim.start();
        }
        invalidate();
    }

    public void setBusy(boolean value) {
        if (busy == value) return;
        busy = value;
        if (busy && motionEnabled) {
            if (pulseAnim == null) {
                pulseAnim = ValueAnimator.ofFloat(0f, 1f);
                pulseAnim.setDuration(900L);
                pulseAnim.setRepeatCount(ValueAnimator.INFINITE);
                pulseAnim.setRepeatMode(ValueAnimator.REVERSE);
                pulseAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                    @Override
                    public void onAnimationUpdate(ValueAnimator animation) {
                        pulse = (Float) animation.getAnimatedValue();
                        invalidate();
                    }
                });
                pulseAnim.start();
            }
        } else {
            cancelPulse();
            pulse = 0f;
        }
        invalidate();
    }

    public void setInteractive(boolean value) {
        interactive = value;
        setEnabled(value);
        setAlpha(value ? 1f : 0.55f);
        invalidate();
    }

    private void cancelProgress() {
        if (progressAnim != null) { progressAnim.cancel(); progressAnim = null; }
    }

    private void cancelPulse() {
        if (pulseAnim != null) { pulseAnim.cancel(); pulseAnim = null; }
    }

    private void cancelAnimations() {
        cancelProgress();
        cancelPulse();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        cancelAnimations();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = resolveSize((int) dp(52f), widthMeasureSpec);
        int height = resolveSize((int) dp(44f), heightMeasureSpec);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = dp(48f);
        float h = dp(28f);
        float left = (getWidth() - w) / 2f;
        float top = (getHeight() - h) / 2f;
        track.set(left, top, left + w, top + h);
        float radius = h / 2f;

        if (checked || progress > 0.001f) {
            float glow = StarTokens.alpha(accent, 0.38f * progress);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(StarTokens.alpha(accent, 0.10f * progress));
            canvas.drawRoundRect(left - dp(4f), top - dp(4f), left + w + dp(4f), top + h + dp(4f), radius + dp(4f), radius + dp(4f), paint);
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, top, 0f, top + h,
                    new int[] { accent, StarTokens.mix(accent, bright, 0.55f) },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(track, radius, radius, paint);
            paint.setShader(null);
            borderPaint.setColor(StarTokens.alpha(bright, 0.38f));
        } else {
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, top, 0f, top + h,
                    new int[] { 0xFF231B50, 0xFF12102F }, null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(track, radius, radius, paint);
            paint.setShader(null);
            borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.25f));
        }
        canvas.drawRoundRect(track, radius, radius, borderPaint);

        float knobRadius = dp(11f);
        float travel = w - dp(4f) - knobRadius * 2f;
        float cx = left + dp(2f) + knobRadius + travel * progress;
        float cy = top + h / 2f;
        float pulseScale = busy ? 1f + 0.06f * pulse : 1f;
        float pressScale = 1f + 0.08f * press;
        float r = knobRadius * pulseScale * pressScale;
        paint.setAlpha(255); paint.setShader(new RadialGradient(cx - r * 0.3f, cy - r * 0.35f, r * 1.6f,
                new int[] { 0xFFFFFFFF, 0xFFF3EFFF, 0xFFD4C6FF, bright },
                new float[] { 0f, 0.35f, 0.68f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, r, paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.65f));
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(dp(1f));
        canvas.drawCircle(cx, cy, r, paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(StarTokens.alpha(0xFF000000, 0.28f));
        canvas.drawCircle(cx, cy + r * 0.55f, r * 0.7f, paint);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!interactive || busy) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downInside = true;
                animatePress(1f);
                return true;
            case MotionEvent.ACTION_MOVE:
                boolean inside = event.getX() >= 0 && event.getX() <= getWidth()
                        && event.getY() >= 0 && event.getY() <= getHeight();
                if (inside != downInside) {
                    downInside = inside;
                    animatePress(inside ? 1f : 0f);
                }
                return true;
            case MotionEvent.ACTION_UP:
                animatePress(0f);
                if (downInside) {
                    downInside = false;
                    performClick();
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
                downInside = false;
                animatePress(0f);
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private void animatePress(final float target) {
        if (!motionEnabled) {
            press = target;
            invalidate();
            return;
        }
        ValueAnimator animator = ValueAnimator.ofFloat(press, target);
        animator.setDuration(140L);
        animator.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                press = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        animator.start();
    }

    @Override
    public boolean performClick() {
        super.performClick();
        if (listener != null) listener.onToggle(this);
        return true;
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.Switch");
        info.setCheckable(true);
        info.setChecked(checked);
        info.setEnabled(interactive && !busy);
    }
}
