package com.starry.menu.ui;

import android.content.Context;

import com.starry.menu.model.AccountRules;

/** Maps account rule keys to localized copy shown in the account page and auth window. */
public final class AccountTexts {
    private AccountTexts() {
    }

    public static String errorText(Context context, String key) {
        if (key == null) return "";
        if (AccountRules.ACCOUNT_EMPTY.equals(key)) return context.getString(R.string.account_error_account_empty);
        if (AccountRules.PASSWORD_EMPTY.equals(key)) return context.getString(R.string.account_error_password_empty);
        if (AccountRules.USERNAME_EMPTY.equals(key)) return context.getString(R.string.account_error_username_empty);
        if (AccountRules.USERNAME_LENGTH.equals(key)) return context.getString(R.string.account_error_username_length);
        if (AccountRules.USERNAME_CHARS.equals(key)) return context.getString(R.string.account_error_username_chars);
        if (AccountRules.USERNAME_EMAIL.equals(key)) return context.getString(R.string.account_error_username_email);
        if (AccountRules.USERNAME_PHONE.equals(key)) return context.getString(R.string.account_error_username_phone);
        if (AccountRules.PASSWORD_LENGTH.equals(key)) return context.getString(R.string.account_error_password_length);
        if (AccountRules.PASSWORD_CHARS.equals(key)) return context.getString(R.string.account_error_password_chars);
        if (AccountRules.PASSWORD_TYPES.equals(key)) return context.getString(R.string.account_error_password_types);
        if (AccountRules.PASSWORD_SAME.equals(key)) return context.getString(R.string.account_error_password_same);
        if (AccountRules.PASSWORD_SIMILAR.equals(key)) return context.getString(R.string.account_error_password_similar);
        if (AccountRules.PASSWORD_COMMON.equals(key)) return context.getString(R.string.account_error_password_common);
        if (AccountRules.CONFIRM_EMPTY.equals(key)) return context.getString(R.string.account_error_confirm_empty);
        if (AccountRules.CONFIRM_MISMATCH.equals(key)) return context.getString(R.string.account_error_confirm_mismatch);
        if (AccountRules.EMAIL_EMPTY.equals(key)) return context.getString(R.string.account_error_email_empty);
        if (AccountRules.EMAIL_QQ_ONLY.equals(key)) return context.getString(R.string.account_error_email_qq_only);
        if (AccountRules.CODE_EMPTY.equals(key)) return context.getString(R.string.account_error_code_empty);
        if (AccountRules.CODE_FORMAT.equals(key)) return context.getString(R.string.account_error_code_format);
        return key;
    }
}
