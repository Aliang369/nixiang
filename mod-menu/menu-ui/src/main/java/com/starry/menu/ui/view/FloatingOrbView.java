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

import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.theme.StarTokens;

public final class FloatingOrbView extends View {
    public interface Listener {
        void onOrbClick();
    }

    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF iconRect = new RectF();
    private final RectF highlight = new RectF();
    private Listener listener;
    private boolean motionEnabled = true;
    private boolean pressed;
    private float phase = 0f;
    private ValueAnimator anim;
    private float pressScale = 1f;

    public FloatingOrbView(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        setClickable(true);
        setFocusable(true);
        setContentDescription(context.getString(R.string.menu_open));
        borderPaint.setStyle(Paint.Style.STROKE);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (!value) {
            if (anim != null) { anim.cancel(); anim = null; }
            phase = 0f;
            pressed = false;
            pressScale = 1f;
        } else {
            startAnim();
        }
        invalidate();
    }

    private void startAnim() {
        if (anim != null) return;
        anim = ValueAnimator.ofFloat(0f, 1f);
        anim.setDuration(5400L);
        anim.setRepeatCount(ValueAnimator.INFINITE);
        anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                phase = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        anim.start();
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        if (motionEnabled) startAnim();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        if (anim != null) { anim.cancel(); anim = null; }
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int size = (int) dp(90f);
        setMeasuredDimension(resolveSize(size, widthMeasureSpec), resolveSize(size, heightMeasureSpec));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float cx = getWidth() / 2f;
        float cy = getHeight() / 2f;
        float orbRadius = dp(33f);
        float floatY = motionEnabled ? (float) Math.sin(phase * Math.PI * 2f) * dp(6f) : 0f;
        float halo = motionEnabled ? 0.5f + 0.5f * (float) Math.sin(phase * Math.PI * 4f) : 0.5f;
        canvas.save();
        canvas.translate(cx, cy + floatY);
        canvas.scale(pressScale, pressScale);

        paint.setAlpha(255); paint.setShader(new RadialGradient(0f, 0f, orbRadius + dp(12f),
                new int[] { StarTokens.alpha(StarTokens.BRAND, 0.26f + 0.14f * halo), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawCircle(0f, 0f, orbRadius + dp(12f), paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(StarTokens.BRAND_SOFT, 0.25f + 0.2f * halo));
        canvas.drawCircle(0f, 0f, orbRadius + dp(9f) * (0.96f + 0.04f * halo), borderPaint);

        paint.setAlpha(255); paint.setShader(new RadialGradient(-orbRadius * 0.32f, -orbRadius * 0.38f, orbRadius * 1.5f,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.52f), StarTokens.alpha(0xFFC4B5FD, 0.30f),
                        StarTokens.alpha(StarTokens.BRAND, 0.34f), StarTokens.alpha(0xFF402C91, 0.62f),
                        StarTokens.alpha(0xFF100E30, 0.88f) },
                new float[] { 0f, 0.22f, 0.46f, 0.72f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(0f, 0f, orbRadius, paint);
        paint.setShader(null);
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.28f));
        canvas.drawCircle(0f, 0f, orbRadius, borderPaint);

        canvas.save();
        canvas.rotate(-24f);
        highlight.set(-dp(15f), -dp(22f), dp(15f), -dp(9f));
        paint.setAlpha(255); paint.setShader(new LinearGradient(highlight.left, highlight.top, highlight.right, highlight.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.24f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawOval(highlight, paint);
        paint.setShader(null);
        canvas.restore();

        float iconSize = dp(31f);
        iconRect.set(-iconSize / 2f, -iconSize / 2f, iconSize / 2f, iconSize / 2f);
        StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
        canvas.restore();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = true;
                pressScale = motionEnabled ? 0.94f : 1f;
                invalidate();
                return true;
            case MotionEvent.ACTION_MOVE:
                boolean inside = isInsideOrb(event.getX(), event.getY());
                if (pressed != inside) {
                    pressed = inside;
                    pressScale = inside && motionEnabled ? 0.94f : 1f;
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
                boolean click = pressed && isInsideOrb(event.getX(), event.getY());
                pressed = false;
                pressScale = 1f;
                invalidate();
                if (click) performClick();
                return true;
            case MotionEvent.ACTION_CANCEL:
                pressed = false;
                pressScale = 1f;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private boolean isInsideOrb(float x, float y) {
        float cx = getWidth() / 2f;
        float cy = getHeight() / 2f;
        float dx = x - cx;
        float dy = y - cy;
        return dx * dx + dy * dy <= dp(44f) * dp(44f);
    }

    @Override
    public boolean performClick() {
        super.performClick();
        if (listener != null) listener.onOrbClick();
        return true;
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.Button");
        info.setContentDescription(getContext().getString(R.string.menu_open));
    }
}
