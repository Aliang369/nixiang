package com.starry.menu.model;

/** Logged-in account snapshot shared by the shell and the host. */
public final class AccountSnapshot {
    private final boolean loggedIn;
    private final String nickname;
    private final String email;

    public AccountSnapshot(boolean loggedIn, String nickname, String email) {
        this.loggedIn = loggedIn;
        this.nickname = nonNull(nickname);
        this.email = nonNull(email);
    }

    private static String nonNull(String value) {
        return value == null ? "" : value;
    }

    public boolean loggedIn() { return loggedIn; }
    public String nickname() { return nickname; }
    public String email() { return email; }
}
