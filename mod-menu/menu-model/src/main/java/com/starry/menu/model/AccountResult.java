package com.starry.menu.model;

/** Outcome of one account gateway call; the callback is invoked on the main thread. */
public final class AccountResult {
    private final boolean ok;
    private final AccountSnapshot account;
    private final String message;

    private AccountResult(boolean ok, AccountSnapshot account, String message) {
        this.ok = ok;
        this.account = account;
        this.message = message == null ? "" : message;
    }

    public static AccountResult success(AccountSnapshot account, String message) {
        return new AccountResult(true, account, message);
    }

    public static AccountResult failure(String message) {
        return new AccountResult(false, null, message);
    }

    public boolean ok() { return ok; }
    public AccountSnapshot account() { return account; }
    public String message() { return message; }
}
