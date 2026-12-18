package com.starry.menu.model;

/** Logged-in account snapshot shared by the shell and the host. */
public final class AccountSnapshot {
    private final boolean loggedIn;
    private final String userId;
    private final String username;
    private final String nickname;
    private final String email;
    private final String avatarUrl;
    private final int points;
    private final int vipLevel;
    private final String vipName;
    private final String vipExpDate;

    public AccountSnapshot(boolean loggedIn, String nickname, String email) {
        this(loggedIn, "", "", nickname, email, "", 0, 0, "", "");
    }

    public AccountSnapshot(boolean loggedIn, String userId, String username, String nickname,
                           String email, String avatarUrl, int points,
                           int vipLevel, String vipName, String vipExpDate) {
        this.loggedIn = loggedIn;
        this.userId = nonNull(userId);
        this.username = nonNull(username);
        this.nickname = nonNull(nickname);
        this.email = nonNull(email);
        this.avatarUrl = nonNull(avatarUrl);
        this.points = points;
        this.vipLevel = vipLevel;
        this.vipName = nonNull(vipName);
        this.vipExpDate = nonNull(vipExpDate);
    }

    private static String nonNull(String value) {
        return value == null ? "" : value;
    }

    public boolean loggedIn() { return loggedIn; }
    public String userId() { return userId; }
    public String username() { return username; }
    public String nickname() { return nickname; }
    public String email() { return email; }
    public String avatarUrl() { return avatarUrl; }
    public int points() { return points; }
    public int vipLevel() { return vipLevel; }
    public String vipName() { return vipName; }
    public String vipExpDate() { return vipExpDate; }
}
