package com.starry.menu.model;

import java.util.Arrays;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;
import java.util.regex.Pattern;

/** Pure-Java validation rules for the account landing, login and registration form. */
public final class AccountRules {
    public static final String ACCOUNT_EMPTY = "account_empty";
    public static final String PASSWORD_EMPTY = "password_empty";
    public static final String USERNAME_EMPTY = "username_empty";
    public static final String USERNAME_LENGTH = "username_length";
    public static final String USERNAME_CHARS = "username_chars";
    public static final String USERNAME_EMAIL = "username_email";
    public static final String USERNAME_PHONE = "username_phone";
    public static final String PASSWORD_LENGTH = "password_length";
    public static final String PASSWORD_CHARS = "password_chars";
    public static final String PASSWORD_TYPES = "password_types";
    public static final String PASSWORD_SAME = "password_same";
    public static final String PASSWORD_SIMILAR = "password_similar";
    public static final String PASSWORD_COMMON = "password_common";
    public static final String CONFIRM_EMPTY = "confirm_empty";
    public static final String CONFIRM_MISMATCH = "confirm_mismatch";
    public static final String EMAIL_EMPTY = "email_empty";
    public static final String EMAIL_QQ_ONLY = "email_qq_only";
    public static final String CODE_EMPTY = "code_empty";
    public static final String CODE_FORMAT = "code_format";

    private static final Pattern EMAIL = Pattern.compile("^[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z]{2,}$");
    private static final Pattern QQ_EMAIL = Pattern.compile("^[A-Za-z0-9._%+-]+@qq\\.com$", Pattern.CASE_INSENSITIVE);
    private static final Pattern PHONE = Pattern.compile("^1\\d{10}$");
    private static final Pattern PASSWORD_PATTERN = Pattern.compile("^[A-Za-z0-9+\\-*/]+$");
    private static final Pattern CODE = Pattern.compile("^\\d{6}$");
    private static final Set<String> COMMON = new HashSet<String>(Arrays.asList(
            "abc12345", "abc123456", "abcd1234", "12345678", "123456789", "1234567890",
            "password", "password1", "qwerty123", "qwe12345", "a1234567", "a12345678",
            "11111111", "88888888", "admin123", "1q2w3e4r", "iloveyou", "00000000"));

    private AccountRules() {
    }

    /** Returns a rule error key or null when the login account is acceptable. */
    public static String validateAccount(String account) {
        return trim(account).isEmpty() ? ACCOUNT_EMPTY : null;
    }

    public static String validateLoginPassword(String password) {
        return password == null || password.isEmpty() ? PASSWORD_EMPTY : null;
    }

    public static String validateUsername(String raw) {
        String value = trim(raw);
        if (value.isEmpty()) return USERNAME_EMPTY;
        if (value.length() < 2 || value.length() > 18) return USERNAME_LENGTH;
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (c == '"' || c == '\'' || c == '<' || c == '>' || c == '&' || c == '\\') {
                return USERNAME_CHARS;
            }
        }
        if (EMAIL.matcher(value).matches()) return USERNAME_EMAIL;
        if (PHONE.matcher(value).matches()) return USERNAME_PHONE;
        return null;
    }

    public static String validateNewPassword(String username, String password) {
        if (password == null || password.isEmpty()) return PASSWORD_EMPTY;
        if (password.length() < 8) return PASSWORD_LENGTH;
        if (!PASSWORD_PATTERN.matcher(password).matches()) return PASSWORD_CHARS;
        boolean letter = false;
        boolean digit = false;
        boolean symbol = false;
        for (int i = 0; i < password.length(); i++) {
            char c = password.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) letter = true;
            else if (c >= '0' && c <= '9') digit = true;
            else symbol = true;
        }
        int kinds = (letter ? 1 : 0) + (digit ? 1 : 0) + (symbol ? 1 : 0);
        if (kinds < 2) return PASSWORD_TYPES;
        String lowerPassword = password.toLowerCase(Locale.US);
        String lowerUser = trim(username).toLowerCase(Locale.US);
        if (!lowerUser.isEmpty()) {
            if (lowerPassword.equals(lowerUser)) return PASSWORD_SAME;
            if (lowerUser.length() >= 2 && lowerPassword.contains(lowerUser)) return PASSWORD_SIMILAR;
            if (lowerPassword.length() >= 2 && lowerUser.contains(lowerPassword)) return PASSWORD_SIMILAR;
        }
        if (COMMON.contains(lowerPassword)) return PASSWORD_COMMON;
        return null;
    }

    public static String validateConfirm(String password, String confirm) {
        if (confirm == null || confirm.isEmpty()) return CONFIRM_EMPTY;
        if (!confirm.equals(password == null ? "" : password)) return CONFIRM_MISMATCH;
        return null;
    }

    public static String validateEmail(String raw) {
        String value = trim(raw);
        if (value.isEmpty()) return EMAIL_EMPTY;
        if (!QQ_EMAIL.matcher(value).matches()) return EMAIL_QQ_ONLY;
        return null;
    }

    public static String validateCode(String raw) {
        String value = trim(raw);
        if (value.isEmpty()) return CODE_EMPTY;
        if (!CODE.matcher(value).matches()) return CODE_FORMAT;
        return null;
    }

    public static String normalizeEmail(String raw) {
        return trim(raw).toLowerCase(Locale.US);
    }

    private static String trim(String value) {
        return value == null ? "" : value.trim();
    }
}
