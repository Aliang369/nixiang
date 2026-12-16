package com.starry.menu.ui.theme;

public enum GlassTier {
    CLEAR("clear", 0xFF0F112A, 0.85f),
    STANDARD("standard", 0xFF121431, 1.0f),
    RICH("rich", 0xFF161A3B, 1.18f);

    public final String key;
    public final int surface;
    public final float highlightScale;

    GlassTier(String key, int surface, float highlightScale) {
        this.key = key;
        this.surface = surface;
        this.highlightScale = highlightScale;
    }

    public static GlassTier fromKey(String key) {
        if ("clear".equals(key)) return CLEAR;
        if ("rich".equals(key)) return RICH;
        return STANDARD;
    }
}
