package com.starry.menu.ui.theme;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.util.TypedValue;

public final class StarTokens {
    public static final int BG_DEEP = 0xFF0E0F23;
    public static final int BG_NIGHT = 0xFF141834;
    public static final int BG_INDIGO = 0xFF1A1B3A;
    public static final int SURFACE = 0xFF252650;
    public static final int PANEL = 0xFF121431;
    public static final int PANEL_DEEP = 0xFF0F112A;
    public static final int PANEL_RAISED = 0xFF171A3C;
    public static final int LINE = 0xFF2B2F5E;
    public static final int LINE_SOFT = 0xFF23264F;
    public static final int SURFACE_2 = 0xFF2D2E5F;
    public static final int BRAND = 0xFF8B5CF6;
    public static final int BRAND_DEEP = 0xFF7C3AED;
    public static final int BRAND_SOFT = 0xFFA78BFA;
    public static final int BRAND_PALE = 0xFFDDD6FE;
    public static final int INK = 0xFFF4F0FF;
    public static final int INK_SOFT = 0xFFE8E8F5;
    public static final int INK_2 = 0xFFB8B8D4;
    public static final int INK_3 = 0xFF7A7A9E;
    public static final int OK = 0xFF7EE0A0;
    public static final int WARN = 0xFFFFE5B4;
    public static final int DANGER = 0xFFE07E7E;
    public static final int DANGER_STRONG = 0xFFF3B2B2;
    public static final int INFO = 0xFF7EB8E0;
    public static final int AURORA_VIOLET = 0xFF8B5CF6;
    public static final int AURORA_CYAN = 0xFF38BDF8;
    public static final int AURORA_PINK = 0xFFF472B6;
    public static final int AURORA_GOLD = 0xFFFBBF24;
    public static final int AURORA_MINT = 0xFF34D399;

    public static final Typeface SANS = Typeface.create("sans-serif", Typeface.NORMAL);
    public static final Typeface MEDIUM = Typeface.create("sans-serif-medium", Typeface.NORMAL);
    public static final Typeface BOLD = Typeface.create("sans-serif", Typeface.BOLD);

    private StarTokens() {
    }

    public static float dp(Context context, float value) {
        return value * context.getResources().getDisplayMetrics().density;
    }

    public static float sp(Context context, float value) {
        return TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, value,
                context.getResources().getDisplayMetrics());
    }

    public static int alpha(int color, float alpha) {
        int a = Math.max(0, Math.min(255, Math.round(Color.alpha(color) * alpha)));
        return (a << 24) | (color & 0x00FFFFFF);
    }

    public static int mix(int from, int to, float t) {
        float f = Math.max(0f, Math.min(1f, t));
        int a = Math.round(Color.alpha(from) + (Color.alpha(to) - Color.alpha(from)) * f);
        int r = Math.round(Color.red(from) + (Color.red(to) - Color.red(from)) * f);
        int g = Math.round(Color.green(from) + (Color.green(to) - Color.green(from)) * f);
        int b = Math.round(Color.blue(from) + (Color.blue(to) - Color.blue(from)) * f);
        return (a << 24) | (r << 16) | (g << 8) | b;
    }
}
