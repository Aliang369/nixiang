package com.starry.menu.ui.theme;

public final class AccentPalette {
    public static final AccentPalette VIOLET = new AccentPalette(0xFF8B5CF6, 0xFFC4B5FD, 0x578B5CF6, 0x338B5CF6);
    public static final AccentPalette CYAN = new AccentPalette(0xFF38BDF8, 0xFFBAE6FD, 0x5738BDF8, 0x3038BDF8);
    public static final AccentPalette PINK = new AccentPalette(0xFFF472B6, 0xFFFBCFE8, 0x57F472B6, 0x30F472B6);
    public static final AccentPalette GOLD = new AccentPalette(0xFFFBBF24, 0xFFFDE68A, 0x4FFBBF24, 0x2EFBBF24);
    public static final AccentPalette MINT = new AccentPalette(0xFF34D399, 0xFFA7F3D0, 0x4D34D399, 0x2E34D399);

    public final int accent;
    public final int bright;
    public final int glow;
    public final int soft;

    private AccentPalette(int accent, int bright, int glow, int soft) {
        this.accent = accent;
        this.bright = bright;
        this.glow = glow;
        this.soft = soft;
    }

    public static AccentPalette forKey(String key) {
        if ("cyan".equals(key)) return CYAN;
        if ("pink".equals(key)) return PINK;
        if ("gold".equals(key)) return GOLD;
        if ("mint".equals(key)) return MINT;
        return VIOLET;
    }
}
