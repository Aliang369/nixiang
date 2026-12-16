package com.starry.menu.ui.draw;

import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;

public final class StarPaint {
    private StarPaint() {
    }

    public static Paint fill(int color) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setStyle(Paint.Style.FILL);
        p.setColor(color);
        return p;
    }

    public static Paint stroke(int color, float width) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(width);
        p.setColor(color);
        return p;
    }

    public static Paint text(int color, float size, android.graphics.Typeface typeface) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(typeface);
        return p;
    }

    public static LinearGradient linear(RectF rect, int[] colors, float[] stops, float angleDeg) {
        double rad = Math.toRadians(angleDeg);
        float dx = (float) Math.cos(rad);
        float dy = (float) Math.sin(rad);
        float cx = rect.centerX();
        float cy = rect.centerY();
        float half = Math.max(rect.width(), rect.height()) / 2f;
        return new LinearGradient(cx - dx * half, cy - dy * half, cx + dx * half, cy + dy * half,
                colors, stops, Shader.TileMode.CLAMP);
    }

    public static RadialGradient radial(float cx, float cy, float radius, int[] colors, float[] stops) {
        return new RadialGradient(cx, cy, Math.max(radius, 0.01f), colors, stops, Shader.TileMode.CLAMP);
    }

    /** Soft glow around a rounded rectangle using layered translucent strokes. */
    public static void drawGlow(Canvas canvas, RectF rect, float radius, int color, float strength, Paint paint) {
        float[] widths = new float[] { 10f, 6f, 3f };
        float[] alphas = new float[] { 0.05f, 0.09f, 0.16f };
        paint.setStyle(Paint.Style.STROKE);
        for (int i = 0; i < widths.length; i++) {
            paint.setStrokeWidth(widths[i]);
            paint.setColor(withAlpha(color, alphas[i] * strength));
            canvas.drawRoundRect(rect, radius, radius, paint);
        }
    }

    public static int withAlpha(int color, float alpha) {
        int a = Math.max(0, Math.min(255, Math.round(255 * alpha)));
        return (a << 24) | (color & 0x00FFFFFF);
    }

    public static void drawGradientText(Canvas canvas, String text, float x, float y, Paint paint,
                                        float left, float right, int[] colors) {
        paint.setAlpha(255); paint.setShader(new LinearGradient(left, 0f, right, 0f, colors, null, Shader.TileMode.CLAMP));
        canvas.drawText(text, x, y, paint);
        paint.setShader(null);
    }
}
