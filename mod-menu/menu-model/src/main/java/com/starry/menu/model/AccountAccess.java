package com.starry.menu.model;

import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.Map;

/** 登录账号的功能解锁状态快照（服务端按账号计算：VIP 等级 / 定制命中 / 积分解锁）。 */
public final class AccountAccess {
    private final boolean valid;
    private final int points;
    private final int vipLevel;
    private final String vipName;
    private final Map<String, Boolean> granted;
    private final Map<String, String> expiresAt;

    private AccountAccess(boolean valid, int points, int vipLevel, String vipName,
                          Map<String, Boolean> granted, Map<String, String> expiresAt) {
        this.valid = valid;
        this.points = points;
        this.vipLevel = vipLevel;
        this.vipName = vipName == null ? "" : vipName;
        this.granted = Collections.unmodifiableMap(new LinkedHashMap<String, Boolean>(
                granted == null ? Collections.<String, Boolean>emptyMap() : granted));
        this.expiresAt = Collections.unmodifiableMap(new LinkedHashMap<String, String>(
                expiresAt == null ? Collections.<String, String>emptyMap() : expiresAt));
    }

    public static AccountAccess none() {
        return new AccountAccess(false, 0, 0, "", null, null);
    }

    public static AccountAccess of(int points, int vipLevel, String vipName,
                                   Map<String, Boolean> granted, Map<String, String> expiresAt) {
        return new AccountAccess(true, points, vipLevel, vipName, granted, expiresAt);
    }

    public boolean isValid() { return valid; }
    public int points() { return points; }
    public int vipLevel() { return vipLevel; }
    public String vipName() { return vipName; }
    public boolean isGranted(String key) { return key != null && Boolean.TRUE.equals(granted.get(key)); }
    public String expiresAt(String key) { return key == null ? null : expiresAt.get(key); }
}
