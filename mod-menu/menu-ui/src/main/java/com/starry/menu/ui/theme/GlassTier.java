package com.starry.menu.ui.theme;

public enum GlassTier {
    CLEAR("clear", 0xFF121431, 0.66f, 10f, 12f, 0.88f),
    STANDARD("standard", 0xFF121431, 0.80f, 18f, 8f, 1.0f),
    RICH("rich", 0xFF151A3A, 0.88f, 26f, 6f, 1.14f);

    public final String key;
    public final int surface;
    public final float surfaceAlpha;
    public final float blurRadiusDp;
    public final float blurDownscale;
    public final float highlightScale;

    GlassTier(String key, int surface, float surfaceAlpha, float blurRadiusDp, float blurDownscale,
              float highlightScale) {
        this.key = key;
        this.surface = surface;
        this.surfaceAlpha = surfaceAlpha;
        this.blurRadiusDp = blurRadiusDp;
        this.blurDownscale = blurDownscale;
        this.highlightScale = highlightScale;
    }

    public static GlassTier fromKey(String key) {
        if ("clear".equals(key)) return CLEAR;
        if ("rich".equals(key)) return RICH;
        return STANDARD;
    }
}
