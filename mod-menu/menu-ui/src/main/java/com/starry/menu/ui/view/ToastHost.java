package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.Build;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.theme.StarTokens;

public final class ToastHost extends ViewGroup {
    private final Context context;
    private final float density;
    private ToastView current;
    private ValueAnimator anim;
    private final Runnable dismissTask = new Runnable() {
        @Override
        public void run() {
            dismiss(true);
        }
    };
    private boolean motionEnabled = true;
    private int safeBottom;

    public ToastHost(Context context) {
        super(context);
        this.context = context;
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setWillNotDraw(true);
    }

    private float dp(float v) { return v * density; }

    public void setSafeBottom(int px) {
        if (safeBottom == px) return;
        safeBottom = px;
        requestLayout();
    }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
    }

    public void show(String message, MenuController.ToastTone tone) {
        removeCallbacks(dismissTask);
        if (anim != null) { anim.cancel(); anim = null; }
        if (current != null) {
            removeView(current);
            current = null;
        }
        if (message == null || message.isEmpty()) return;
        current = new ToastView(context, message, tone);
        addView(current);
        requestLayout();
        post(new Runnable() {
            @Override
            public void run() {
                if (current == null) return;
                if (!motionEnabled) {
                    current.setAlpha(1f);
                    current.setTranslationY(0f);
                    current.setScaleX(1f);
                    current.setScaleY(1f);
                    postDelayed(dismissTask, 2900L);
                    return;
                }
                current.setAlpha(0f);
                current.setTranslationY(dp(10f));
                current.setScaleX(0.97f);
                current.setScaleY(0.97f);
                anim = ValueAnimator.ofFloat(0f, 1f);
                anim.setDuration(280L);
                anim.setInterpolator(new DecelerateInterpolator(1.6f));
                anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                    @Override
                    public void onAnimationUpdate(ValueAnimator animation) {
                        if (current == null) return;
                        float t = (Float) animation.getAnimatedValue();
                        current.setAlpha(t);
                        current.setTranslationY((1f - t) * dp(10f));
                        float s = 0.97f + 0.03f * t;
                        current.setScaleX(s);
                        current.setScaleY(s);
                    }
                });
                anim.start();
                postDelayed(dismissTask, 2900L);
            }
        });
    }

    private void dismiss(boolean animate) {
        removeCallbacks(dismissTask);
        if (current == null) return;
        if (!animate || !motionEnabled) {
            removeView(current);
            current = null;
            return;
        }
        if (anim != null) { anim.cancel(); anim = null; }
        final ToastView view = current;
        anim = ValueAnimator.ofFloat(1f, 0f);
        anim.setDuration(220L);
        anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                float t = (Float) animation.getAnimatedValue();
                view.setAlpha(t);
                view.setTranslationY((1f - t) * dp(6f));
            }
        });
        anim.addListener(new android.animation.AnimatorListenerAdapter() {
            @Override
            public void onAnimationEnd(android.animation.Animator animation) {
                if (current == view) {
                    removeView(view);
                    current = null;
                }
            }
        });
        anim.start();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        if (current != null) {
            int maxW = Math.min((int) dp(390f), Math.max(0, width - (int) dp(32f)));
            current.measure(MeasureSpec.makeMeasureSpec(maxW, MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
        }
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (current == null) return;
        int width = getWidth();
        int height = getHeight();
        int cw = current.getMeasuredWidth();
        int ch = current.getMeasuredHeight();
        int left = (width - cw) / 2;
        int top = height - safeBottom - (int) dp(26f) - ch;
        current.layout(left, top, left + cw, top + ch);
    }

    @Override
    public boolean onTouchEvent(android.view.MotionEvent event) {
        return false;
    }

    private static final class ToastView extends View {
        private final float density;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final TextPaint textPaint;
        private final String message;
        private final MenuController.ToastTone tone;
        private final RectF rect = new RectF();
        private final RectF borderRect = new RectF();
        private final RectF iconRect = new RectF();
        private StaticLayout layout;
        private int layoutWidth = -1;

        ToastView(Context context, String message, MenuController.ToastTone tone) {
            super(context);
            density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
            this.message = message;
            this.tone = tone == null ? MenuController.ToastTone.INFO : tone;
            textPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
            textPaint.setColor(StarTokens.INK_SOFT);
            textPaint.setTextSize(StarTokens.sp(context, 11.5f));
            textPaint.setTypeface(StarTokens.SANS);
            borderPaint.setStyle(Paint.Style.STROKE);
            borderPaint.setStrokeWidth(dp(1f));
        }

        private float dp(float v) { return v * density; }

        private int toneColor() {
            if (tone == MenuController.ToastTone.SUCCESS) return StarTokens.OK;
            if (tone == MenuController.ToastTone.ERROR) return StarTokens.DANGER;
            return StarTokens.INFO;
        }

        private String toneIcon() {
            if (tone == MenuController.ToastTone.SUCCESS) return "check";
            if (tone == MenuController.ToastTone.ERROR) return "alert";
            return "info";
        }

        private int toneDark() {
            if (tone == MenuController.ToastTone.SUCCESS) return 0xFF0C2F20;
            if (tone == MenuController.ToastTone.ERROR) return 0xFF3D151C;
            return 0xFF102539;
        }

        private void buildLayout(int maxWidth) {
            int textWidth = Math.max((int) dp(40f), maxWidth - (int) dp(28f) - (int) dp(18f) - (int) dp(8f));
            if (textWidth == layoutWidth && layout != null) return;
            layoutWidth = textWidth;
            layout = com.starry.menu.ui.draw.TextLayouts.build(message, textPaint, textWidth, 2, 1.15f);
        }

        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            int maxWidth = MeasureSpec.getSize(widthMeasureSpec);
            buildLayout(maxWidth);
            float maxLine = 0f;
            for (int i = 0; i < layout.getLineCount(); i++) {
                maxLine = Math.max(maxLine, layout.getLineWidth(i));
            }
            int width = (int) Math.ceil(dp(28f) + dp(18f) + dp(8f) + maxLine);
            width = Math.min(width, maxWidth);
            int height = (int) Math.ceil(Math.max(dp(38f), dp(20f) + layout.getHeight()));
            setMeasuredDimension(width, height);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            rect.set(0f, 0f, getWidth(), getHeight());
            float radius = dp(15f);
            paint.setShader(null);
            paint.setColor(StarTokens.alpha(0xFF18163B, 0.88f));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setAlpha(255);
            paint.setShader(new LinearGradient(0f, 0f, 0f, getHeight(),
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.10f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            float stroke = dp(1f);
            float borderInset = stroke / 2f;
            borderRect.set(borderInset, borderInset, getWidth() - borderInset, getHeight() - borderInset);
            float borderRadius = Math.max(0f, radius - borderInset);
            borderPaint.setStrokeWidth(stroke);
            borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.16f));
            canvas.drawRoundRect(borderRect, borderRadius, borderRadius, borderPaint);
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, 0f, dp(18f),
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.10f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);

            float iconCx = dp(14f) + dp(9f);
            float iconCy = getHeight() / 2f;
            paint.setAlpha(255); paint.setShader(new RadialGradient(iconCx, iconCy, dp(14f),
                    new int[] { StarTokens.alpha(toneColor(), 0.35f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawCircle(iconCx, iconCy, dp(14f), paint);
            paint.setShader(null);
            paint.setColor(toneColor());
            canvas.drawCircle(iconCx, iconCy, dp(9f), paint);
            iconRect.set(iconCx - dp(6f), iconCy - dp(6f), iconCx + dp(6f), iconCy + dp(6f));
            StarIcons.draw(canvas, toneIcon(), iconRect, toneDark(), iconStroke, iconFill);

            if (layout != null) {
                canvas.save();
                canvas.translate(dp(14f) + dp(18f) + dp(8f), (getHeight() - layout.getHeight()) / 2f);
                layout.draw(canvas);
                canvas.restore();
            }
        }
    }
}
