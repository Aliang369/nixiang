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

import com.starry.menu.model.ActionTone;
import com.starry.menu.ui.R;
import com.starry.menu.ui.theme.StarTokens;

public final class GlassButton extends View {
    public interface Listener {
        void onClick(GlassButton button);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint border = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint textPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final RectF rect = new RectF();
    private final RectF borderRect = new RectF();
    private final float density;
    private String label = "";
    private String processingLabel;
    private ActionTone tone = ActionTone.GHOST;
    private boolean busy;
    private boolean interactive = true;
    private boolean pressed;
    private float spin;
    private ValueAnimator spinner;
    private Listener listener;

    public GlassButton(Context context) {
        super(context);
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        textPaint.setTypeface(StarTokens.MEDIUM);
        textPaint.setTextSize(StarTokens.sp(context, 12f));
        processingLabel = context.getString(R.string.menu_processing);
        border.setStyle(Paint.Style.STROKE);
        border.setStrokeWidth(dp(1f));
        setClickable(true);
        setFocusable(true);
    }

    private float dp(float v) { return v * density; }

    public void setLabel(String value) {
        label = value == null ? "" : value;
        requestLayout();
        invalidate();
    }

    public void setTone(ActionTone value) {
        tone = value == null ? ActionTone.GHOST : value;
        invalidate();
    }

    public void setListener(Listener value) { this.listener = value; }

    public void setBusy(boolean value) {
        if (busy == value) return;
        busy = value;
        if (busy) {
            startSpinner();
        } else {
            stopSpinner();
        }
        requestLayout();
        invalidate();
    }

    public void setInteractive(boolean value) {
        interactive = value;
        setEnabled(value);
        setAlpha(value ? 1f : 0.55f);
        invalidate();
    }

    private void startSpinner() {
        if (spinner != null) return;
        spinner = ValueAnimator.ofFloat(0f, 1f);
        spinner.setDuration(800L);
        spinner.setRepeatCount(ValueAnimator.INFINITE);
        spinner.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                spin = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        spinner.start();
    }

    private void stopSpinner() {
        if (spinner != null) {
            spinner.cancel();
            spinner = null;
        }
        spin = 0f;
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        stopSpinner();
    }

    private String currentLabel() {
        return busy ? processingLabel : label;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        float textWidth = textPaint.measureText(currentLabel());
        float spinnerWidth = busy ? dp(18f) : 0f;
        int desiredWidth = (int) Math.ceil(Math.max(dp(78f), textWidth + dp(28f) + spinnerWidth));
        int desiredHeight = (int) dp(34f);
        setMeasuredDimension(resolveSize(desiredWidth, widthMeasureSpec),
                resolveSize(desiredHeight, heightMeasureSpec));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        rect.set(0f, 0f, getWidth(), getHeight());
        float radius = getHeight() / 2f;
        float stroke = dp(1f);
        float inset = stroke / 2f;
        borderRect.set(inset, inset, getWidth() - inset, getHeight() - inset);
        float borderRadius = borderRect.height() / 2f;
        float scale = pressed ? 0.965f : 1f;
        canvas.save();
        canvas.scale(scale, scale, getWidth() / 2f, getHeight() / 2f);
        paint.setShader(null);
        if (tone == ActionTone.PRIMARY) {
            paint.setShader(null);
            paint.setAlpha(255);
            paint.setColor(StarTokens.alpha(0xFF8B5CF6, pressed ? 0.32f : 0.18f));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(new LinearGradient(0f, 0f, 0f, getHeight(),
                    new int[] { StarTokens.alpha(0xFFFFFFFF, pressed ? 0.16f : 0.10f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            border.setColor(StarTokens.alpha(StarTokens.BRAND_PALE, pressed ? 0.75f : 0.45f));
            border.setStrokeWidth(stroke);
            canvas.drawRoundRect(borderRect, borderRadius, borderRadius, border);
            textPaint.setColor(0xFFEDE7FF);
        } else if (tone == ActionTone.DANGER) {
            paint.setColor(StarTokens.alpha(0xFF8D3643, 0.30f));
            canvas.drawRoundRect(rect, radius, radius, paint);
            border.setColor(StarTokens.alpha(StarTokens.DANGER, 0.28f));
            border.setStrokeWidth(stroke);
            canvas.drawRoundRect(borderRect, borderRadius, borderRadius, border);
            textPaint.setColor(0xFFFFE4E4);
        } else {
            paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.08f));
            canvas.drawRoundRect(rect, radius, radius, paint);
            border.setColor(StarTokens.alpha(0xFFFFFFFF, 0.24f));
            border.setStrokeWidth(stroke);
            canvas.drawRoundRect(borderRect, borderRadius, borderRadius, border);
            textPaint.setColor(0xFFF6F3FF);
        }

        String text = currentLabel();
        float textWidth = textPaint.measureText(text);
        float total = textWidth + (busy ? dp(18f) : 0f);
        float startX = (getWidth() - total) / 2f;
        float baseline = getHeight() / 2f - (textPaint.descent() + textPaint.ascent()) / 2f;
        if (busy) {
            float r = dp(6f);
            float cx = startX + r;
            float cy = getHeight() / 2f;
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp(1.6f));
            paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.28f));
            canvas.drawCircle(cx, cy, r, paint);
            paint.setColor(0xFFFFFFFF);
            canvas.drawArc(cx - r, cy - r, cx + r, cy + r, spin * 360f - 90f, 110f, false, paint);
            paint.setStyle(Paint.Style.FILL);
        }
        float tx = startX + (busy ? dp(18f) : 0f);
        canvas.drawText(text, tx, baseline, textPaint);
        canvas.restore();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!interactive || busy) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = true;
                invalidate();
                return true;
            case MotionEvent.ACTION_MOVE:
                boolean inside = event.getX() >= 0 && event.getX() <= getWidth()
                        && event.getY() >= 0 && event.getY() <= getHeight();
                if (pressed != inside) { pressed = inside; invalidate(); }
                return true;
            case MotionEvent.ACTION_UP:
                boolean click = pressed;
                pressed = false;
                invalidate();
                if (click) performClick();
                return true;
            case MotionEvent.ACTION_CANCEL:
                pressed = false;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    @Override
    public boolean performClick() {
        super.performClick();
        if (listener != null) listener.onClick(this);
        return true;
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.Button");
        info.setText(currentLabel());
        info.setEnabled(interactive && !busy);
    }
}
