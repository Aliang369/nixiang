package com.starry.menu.model;

/** 后台功能解锁规则（单选）：free / vip / custom / points（day=24 小时 / permanent=永久）。 */
public final class FeatureRule {
    public static final String TYPE_FREE = "free";
    public static final String TYPE_VIP = "vip";
    public static final String TYPE_CUSTOM = "custom";
    public static final String TYPE_POINTS = "points";
    public static final String MODE_DAY = "day";
    public static final String MODE_PERMANENT = "permanent";

    private static final FeatureRule FREE = new FeatureRule(TYPE_FREE, 0, "", 0, "");

    private final String type;
    private final int vipLevel;
    private final String vipName;
    private final int pointsCost;
    private final String pointsMode;

    public FeatureRule(String type, int vipLevel, String vipName, int pointsCost, String pointsMode) {
        String t = type == null ? "" : type.trim().toLowerCase();
        if (!TYPE_VIP.equals(t) && !TYPE_CUSTOM.equals(t) && !TYPE_POINTS.equals(t)) t = TYPE_FREE;
        this.type = t;
        this.vipLevel = vipLevel;
        this.vipName = vipName == null ? "" : vipName;
        this.pointsCost = pointsCost;
        String m = pointsMode == null ? "" : pointsMode.trim().toLowerCase();
        if (TYPE_POINTS.equals(t)) {
            this.pointsMode = MODE_PERMANENT.equals(m) ? MODE_PERMANENT : MODE_DAY;
        } else {
            this.pointsMode = "";
        }
    }

    public static FeatureRule free() { return FREE; }

    public static FeatureRule vip(int level, String name) {
        return new FeatureRule(TYPE_VIP, level, name, 0, "");
    }

    public static FeatureRule custom() { return new FeatureRule(TYPE_CUSTOM, 0, "", 0, ""); }

    public static FeatureRule points(int cost, String mode) {
        return new FeatureRule(TYPE_POINTS, 0, "", cost, mode);
    }

    public String type() { return type; }
    public boolean isFree() { return TYPE_FREE.equals(type); }
    public boolean isVip() { return TYPE_VIP.equals(type); }
    public boolean isCustom() { return TYPE_CUSTOM.equals(type); }
    public boolean isPoints() { return TYPE_POINTS.equals(type); }
    public int vipLevel() { return vipLevel; }
    public String vipName() { return vipName; }
    public int pointsCost() { return pointsCost; }
    public String pointsMode() { return pointsMode; }
    public boolean isPermanent() { return MODE_PERMANENT.equals(pointsMode); }
}
