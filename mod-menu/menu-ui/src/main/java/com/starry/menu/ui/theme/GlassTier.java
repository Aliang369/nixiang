package com.starry.menu.ui.theme;

public enum GlassTier {
    CLEAR("clear", 10f, 12f, 0.10f, 0.60f, 0.88f),
    STANDARD("standard", 18f, 8f, 0.17f, 0.70f, 1.0f),
    RICH("rich", 26f, 6f, 0.21f, 0.77f, 1.12f);

    public final String key;
    public final float blurRadiusDp;
    public final float blurDownscale;
    public final float panelTopAlpha;
    public final float panelBottomAlpha;
    public final float highlightScale;

    GlassTier(String key, float blurRadiusDp, float blurDownscale, float panelTopAlpha,
              float panelBottomAlpha, float highlightScale) {
        this.key = key;
        this.blurRadiusDp = blurRadiusDp;
        this.blurDownscale = blurDownscale;
        this.panelTopAlpha = panelTopAlpha;
        this.panelBottomAlpha = panelBottomAlpha;
        this.highlightScale = highlightScale;
    }

    public static GlassTier fromKey(String key) {
        if ("clear".equals(key)) return CLEAR;
        if ("rich".equals(key)) return RICH;
        return STANDARD;
    }
}
