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
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.ui.draw.SvgPathParser;
import com.starry.menu.ui.theme.StarTokens;

/** Glass pill switch: glossy sphere knob with a small star mark when on. */
public final class GlassSwitch extends View {
    public interface Listener {
        void onToggle(GlassSwitch view);
    }

    private static final Path STAR_PATH = SvgPathParser.parse("M12 3l1.7 5.3L19 9.8l-4.5 3.1L16 18l-4-2.8L8 18l1.5-5.1L5 9.8l5.3-1.5L12 3Z");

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
        density = StarTokens.DESIGN_DENSITY;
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
            progressAnim.setInterpolator(new DecelerateInterpolator(1.5f));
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
        int width = resolveSize((int) dp(58f), widthMeasureSpec);
        int height = resolveSize((int) dp(44f), heightMeasureSpec);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = dp(52f);
        float h = dp(30f);
        float left = (getWidth() - w) / 2f;
        float top = (getHeight() - h) / 2f;
        track.set(left, top, left + w, top + h);
        float radius = h / 2f;
        float p = Math.max(0f, Math.min(1f, progress));
        paint.setStyle(Paint.Style.FILL);
        if (p > 0.01f) {
            paint.setShader(new LinearGradient(left, top, left + w, top + h,
                    new int[] { StarTokens.mix(0xFF241E4E, accent, p),
                            StarTokens.mix(0xFF17152F, bright, p) },
                    new float[] { 0f, 1f }, Shader.TileMode.CLAMP));
        } else {
            paint.setShader(new LinearGradient(left, top, left, top + h,
                    new int[] { 0xFF23264F, 0xFF131530 }, null, Shader.TileMode.CLAMP));
        }
        canvas.drawRoundRect(track, radius, radius, paint);
        paint.setShader(null);
        paint.setShader(new LinearGradient(0f, top + h * 0.45f, 0f, top + h,
                new int[] { 0x00000000, StarTokens.alpha(0xFF000000, 0.22f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(track, radius, radius, paint);
        paint.setShader(null);
        paint.setShader(new LinearGradient(0f, top, 0f, top + h * 0.55f,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.16f + 0.10f * p), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(track, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setColor(p > 0.01f
                ? StarTokens.mix(StarTokens.alpha(0xFFFFFFFF, 0.16f), StarTokens.alpha(0xFFFFFFFF, 0.42f), p)
                : StarTokens.alpha(0xFFFFFFFF, 0.16f));
        canvas.drawRoundRect(track, radius, radius, borderPaint);

        float knobRadius = dp(12f);
        float travel = w - dp(6f) - knobRadius * 2f;
        float cx = left + dp(3f) + knobRadius + travel * p;
        float cy = top + h / 2f;
        float scale = (1f + 0.06f * pulse * (busy ? 1f : 0f)) * (1f + 0.06f * press);
        float r = knobRadius * scale;
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(StarTokens.alpha(0xFF000000, 0.30f));
        canvas.drawCircle(cx, cy + dp(1.6f), r * 0.96f, paint);
        paint.setShader(new RadialGradient(cx - r * 0.34f, cy - r * 0.40f, r * 1.65f,
                new int[] { 0xFFFFFFFF, 0xFFF6F2FF, 0xFFDDD2FF, 0xFFB9A2FF },
                new float[] { 0f, 0.36f, 0.70f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, r, paint);
        paint.setShader(null);
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.75f));
        canvas.drawCircle(cx, cy, r, borderPaint);
        paint.setShader(new RadialGradient(cx + r * 0.22f, cy + r * 0.46f, r * 1.1f,
                new int[] { 0x00000000, StarTokens.alpha(accent, 0.22f * p) },
                null, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, r * 0.96f, paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.92f));
        canvas.drawCircle(cx - r * 0.32f, cy - r * 0.36f, r * 0.20f, paint);
        if (p > 0.35f) {
            float starSize = dp(11f);
            canvas.save();
            canvas.translate(cx - starSize / 2f, cy - starSize / 2f);
            canvas.scale(starSize / 24f, starSize / 24f);
            paint.setColor(StarTokens.alpha(accent, 0.92f * Math.min(1f, (p - 0.35f) / 0.4f)));
            canvas.drawPath(STAR_PATH, paint);
            canvas.restore();
        }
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
