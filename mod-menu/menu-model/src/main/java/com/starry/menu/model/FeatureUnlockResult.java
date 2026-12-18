package com.starry.menu.model;

/** 积分解锁结果（成功带提示文案与最新积分余额，失败带错误提示）。 */
public final class FeatureUnlockResult {
    private final boolean ok;
    private final String message;
    private final int points;
    private final boolean alreadyUnlocked;

    private FeatureUnlockResult(boolean ok, String message, int points, boolean alreadyUnlocked) {
        this.ok = ok;
        this.message = message == null ? "" : message;
        this.points = points;
        this.alreadyUnlocked = alreadyUnlocked;
    }

    public static FeatureUnlockResult success(String message, int points, boolean alreadyUnlocked) {
        return new FeatureUnlockResult(true, message, points, alreadyUnlocked);
    }

    public static FeatureUnlockResult failure(String message) {
        return new FeatureUnlockResult(false, message, 0, false);
    }

    public boolean ok() { return ok; }
    public String message() { return message; }
    public int points() { return points; }
    public boolean alreadyUnlocked() { return alreadyUnlocked; }
}
