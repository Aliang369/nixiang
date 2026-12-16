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
import android.view.View;

import com.starry.menu.ui.theme.StarTokens;

import java.util.Random;

/** Host stage backdrop: deep night gradient, aurora ribbons, stars, planet and mountains. */
public final class StarlightBackdropView extends View {
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path mountainPath = new Path();
    private final RectF scratch = new RectF();
    private final float[] starX = new float[120];
    private final float[] starY = new float[120];
    private final float[] starR = new float[120];
    private final float[] starAlpha = new float[120];
    private final float[] starPhase = new float[120];
    private final float[] starSpeed = new float[120];
    private boolean motionEnabled = true;
    private float phase = 0.25f;
    private ValueAnimator anim;

    public StarlightBackdropView(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        borderPaint.setStyle(Paint.Style.STROKE);
        Random random = new Random(20261217L);
        for (int i = 0; i < starX.length; i++) {
            starX[i] = random.nextFloat();
            starY[i] = random.nextFloat() * 0.82f;
            starR[i] = 0.55f + random.nextFloat() * 1.15f;
            starAlpha[i] = 0.25f + random.nextFloat() * 0.65f;
            starPhase[i] = random.nextFloat() * 6.283f;
            starSpeed[i] = 0.5f + random.nextFloat() * 1.2f;
        }
    }

    private float dp(float v) { return v * density; }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (!value) {
            if (anim != null) { anim.cancel(); anim = null; }
            phase = 0.25f;
        } else if (isAttachedToWindow()) {
            startAnim();
        }
        invalidate();
    }

    private void startAnim() {
        if (anim != null) return;
        anim = ValueAnimator.ofFloat(0f, 1f);
        anim.setDuration(20000L);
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
    protected void onDraw(Canvas canvas) {
        int w = getWidth();
        int h = getHeight();
        if (w <= 0 || h <= 0) return;

        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, w, h,
                new int[] { 0xFF0B0D20, 0xFF121534, 0xFF0C0D20 },
                new float[] { 0f, 0.46f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(0f, 0f, w, h, paint);
        paint.setShader(null);

        float minDim = Math.min(w, h);
        drawRadial(canvas, w * 0.5f, h * 0.05f, Math.max(w, h) * 0.72f,
                new int[] { StarTokens.alpha(0xFF463BA8, 0.40f), 0x00FFFFFF });
        drawRadial(canvas, w * 0.15f, h * 1.0f, Math.max(w, h) * 0.62f,
                new int[] { StarTokens.alpha(0xFF323EAA, 0.22f), 0x00FFFFFF });
        drawRadial(canvas, w * 0.9f, h * 0.8f, Math.max(w, h) * 0.5f,
                new int[] { StarTokens.alpha(StarTokens.BRAND_DEEP, 0.16f), 0x00FFFFFF });

        // aurora ribbons
        float drift1 = motionEnabled ? (float) Math.sin(phase * Math.PI * 2f) : 0f;
        float drift2 = motionEnabled ? (float) Math.cos(phase * Math.PI * 2f) : 0f;
        drawRadial(canvas, w * 0.08f + drift1 * w * 0.06f, h * 0.12f + drift1 * h * 0.04f, minDim * 0.78f,
                new int[] { StarTokens.alpha(StarTokens.AURORA_VIOLET, 0.42f), 0x00FFFFFF });
        drawRadial(canvas, w * 0.92f - drift2 * w * 0.05f, h * 0.34f + drift2 * h * 0.05f, minDim * 0.66f,
                new int[] { StarTokens.alpha(StarTokens.AURORA_CYAN, 0.26f), 0x00FFFFFF });
        drawRadial(canvas, w * 0.42f + drift2 * w * 0.04f, h * 0.98f - drift1 * h * 0.03f, minDim * 0.74f,
                new int[] { StarTokens.alpha(StarTokens.AURORA_PINK, 0.24f), 0x00FFFFFF });

        // stars
        for (int i = 0; i < starX.length; i++) {
            float alpha = starAlpha[i];
            if (motionEnabled) {
                alpha *= 0.58f + 0.42f * (float) Math.sin(phase * 6.283f * 2f * starSpeed[i] + starPhase[i]);
            }
            float x = starX[i] * w + (motionEnabled ? (float) Math.sin(phase * 6.283f + starPhase[i]) * dp(2f) : 0f);
            float y = starY[i] * h;
            float r = dp(starR[i]);
            paint.setColor(StarTokens.alpha(i % 4 == 0 ? 0xFFC4B5FD : 0xFFFFFFFF, alpha));
            canvas.drawCircle(x, y, r, paint);
            if (r > dp(1.2f)) {
                paint.setAlpha(255); paint.setShader(new RadialGradient(x, y, r * 5f,
                        new int[] { StarTokens.alpha(0xFFDDD6FE, alpha * 0.45f), 0x00FFFFFF },
                        null, Shader.TileMode.CLAMP));
                canvas.drawCircle(x, y, r * 5f, paint);
                paint.setShader(null);
            }
        }

        // planet and rings
        float planetRadius = minDim * 0.24f;
        float px = w * 0.86f;
        float py = h * 0.24f;
        paint.setAlpha(255); paint.setShader(new RadialGradient(px - planetRadius * 0.32f, py - planetRadius * 0.36f, planetRadius * 1.5f,
                new int[] { 0xFFF4F0FF, 0xFFD8CCFF, 0xFFB39BFF, 0xFF8054E8, 0xFF41258D, 0xFF1A1748 },
                new float[] { 0f, 0.11f, 0.24f, 0.43f, 0.68f, 0.88f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(px, py, planetRadius, paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(StarTokens.BRAND_SOFT, 0.12f));
        canvas.drawCircle(px, py, planetRadius * 1.12f, paint);
        canvas.save();
        canvas.rotate(-22f, px, py);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFD6C6FF, 0.30f));
        scratch.set(px - planetRadius * 1.55f, py - planetRadius * 0.46f,
                px + planetRadius * 1.55f, py + planetRadius * 0.46f);
        canvas.drawOval(scratch, borderPaint);
        borderPaint.setColor(StarTokens.alpha(StarTokens.BRAND_SOFT, 0.15f));
        scratch.set(px - planetRadius * 1.78f, py - planetRadius * 0.56f,
                px + planetRadius * 1.78f, py + planetRadius * 0.56f);
        canvas.drawOval(scratch, borderPaint);
        canvas.restore();

        // mountains
        mountainPath.reset();
        mountainPath.moveTo(-w * 0.1f, h * 0.98f);
        mountainPath.quadTo(w * 0.12f, h * 0.70f, w * 0.36f, h * 0.84f);
        mountainPath.quadTo(w * 0.52f, h * 0.72f, w * 0.72f, h * 0.90f);
        mountainPath.quadTo(w * 0.88f, h * 0.76f, w * 1.12f, h * 0.86f);
        mountainPath.lineTo(w * 1.12f, h * 1.04f);
        mountainPath.lineTo(-w * 0.1f, h * 1.04f);
        mountainPath.close();
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, h * 0.72f, 0f, h,
                new int[] { 0xFF252A72, 0xFF14173E, 0xFF0B0D26 },
                new float[] { 0f, 0.6f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawPath(mountainPath, paint);
        mountainPath.reset();
        mountainPath.moveTo(w * 0.44f, h * 1.02f);
        mountainPath.quadTo(w * 0.66f, h * 0.76f, w * 0.86f, h * 0.90f);
        mountainPath.quadTo(w * 1.0f, h * 0.84f, w * 1.16f, h * 0.92f);
        mountainPath.lineTo(w * 1.16f, h * 1.04f);
        mountainPath.close();
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, h * 0.76f, 0f, h,
                new int[] { 0xFF3D2D80, 0xFF1D184F, 0xFF0D0D27 },
                new float[] { 0f, 0.56f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawPath(mountainPath, paint);
        paint.setShader(null);

        drawRadial(canvas, w * 0.06f, h * 0.82f, minDim * 0.5f,
                new int[] { StarTokens.alpha(0xFF697CFF, 0.26f), 0x00FFFFFF });

        // vignette
        paint.setAlpha(255); paint.setShader(new RadialGradient(w * 0.5f, h * 0.48f, Math.max(w, h) * 0.75f,
                new int[] { 0x00000000, 0x00000000, StarTokens.alpha(0xFF040510, 0.58f) },
                new float[] { 0f, 0.40f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(0f, 0f, w, h, paint);
        paint.setShader(null);
    }

    private void drawRadial(Canvas canvas, float cx, float cy, float radius, int[] colors) {
        if (radius <= 0f) return;
        paint.setAlpha(255); paint.setShader(new RadialGradient(cx, cy, radius, colors, new float[] { 0f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, radius, paint);
        paint.setShader(null);
    }
}
