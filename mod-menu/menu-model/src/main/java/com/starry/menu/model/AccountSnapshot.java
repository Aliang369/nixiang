package com.starry.menu.model;

public final class AccountSnapshot {
    private final boolean loggedIn;
    private final String nickname;
    private final String uid;
    private final String membershipLabel;
    private final String benefitsSummary;
    private final String expiresAt;
    private final boolean deviceBound;
    private final String deviceName;
    private final String connectionLabel;
    private final ConnectionState connectionState;

    public AccountSnapshot(boolean loggedIn, String nickname, String uid, String membershipLabel,
                           String benefitsSummary, String expiresAt, boolean deviceBound,
                           String deviceName, String connectionLabel, ConnectionState connectionState) {
        this.loggedIn = loggedIn;
        this.nickname = nonNull(nickname);
        this.uid = nonNull(uid);
        this.membershipLabel = nonNull(membershipLabel);
        this.benefitsSummary = nonNull(benefitsSummary);
        this.expiresAt = nonNull(expiresAt);
        this.deviceBound = deviceBound;
        this.deviceName = nonNull(deviceName);
        this.connectionLabel = nonNull(connectionLabel);
        this.connectionState = connectionState == null ? ConnectionState.DISCONNECTED : connectionState;
    }

    private static String nonNull(String value) {
        return value == null ? "" : value;
    }

    public boolean loggedIn() { return loggedIn; }
    public String nickname() { return nickname; }
    public String uid() { return uid; }
    public String membershipLabel() { return membershipLabel; }
    public String benefitsSummary() { return benefitsSummary; }
    public String expiresAt() { return expiresAt; }
    public boolean deviceBound() { return deviceBound; }
    public String deviceName() { return deviceName; }
    public String connectionLabel() { return connectionLabel; }
    public ConnectionState connectionState() { return connectionState; }
}
