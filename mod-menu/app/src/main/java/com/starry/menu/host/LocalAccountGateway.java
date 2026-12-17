package com.starry.menu.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;

import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountResult;
import com.starry.menu.model.AccountRules;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.ui.AccountTexts;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.security.SecureRandom;
import java.util.Collections;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;

/** Local account store: salted password hashes, 5-minute QQ email codes and the current session. */
public final class LocalAccountGateway implements AccountGateway {
    public interface Listener {
        void onAccountChanged(AccountSnapshot account);
    }

    private static final String PREFS_NAME = "starlight_accounts";
    private static final String KEY_SESSION = "session.username";
    private static final String KEY_USERS = "users";
    private static final long CODE_TTL_MS = 5L * 60L * 1000L;
    private static final long LATENCY_MS = 260L;

    private final Context context;
    private final SharedPreferences prefs;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final SecureRandom random = new SecureRandom();
    private final Listener listener;
    private AccountSnapshot current;

    public LocalAccountGateway(Context context, Listener listener) {
        this.context = context.getApplicationContext();
        this.prefs = this.context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        this.listener = listener;
        this.current = resolveSession();
    }

    public AccountSnapshot currentSnapshot() {
        return current;
    }

    @Override
    public void sendCode(String emailRaw, final Callback callback) {
        final String email = AccountRules.normalizeEmail(emailRaw);
        post(new Runnable() {
            @Override
            public void run() {
                String error = AccountRules.validateEmail(email);
                if (error != null) {
                    deliver(callback, AccountResult.failure(AccountTexts.errorText(context, error)));
                    return;
                }
                String code = String.format(Locale.US, "%06d", random.nextInt(1000000));
                long expiresAt = System.currentTimeMillis() + CODE_TTL_MS;
                prefs.edit().putString("code." + email, code + "|" + expiresAt).apply();
                deliver(callback, AccountResult.success(current,
                        context.getString(R.string.account_code_sent, email, code)));
            }
        });
    }

    @Override
    public void login(String accountRaw, String passwordRaw, final Callback callback) {
        final String account = accountRaw == null ? "" : accountRaw.trim();
        final String password = passwordRaw == null ? "" : passwordRaw;
        post(new Runnable() {
            @Override
            public void run() {
                String error = AccountRules.validateAccount(account);
                if (error == null) error = AccountRules.validateLoginPassword(password);
                if (error != null) {
                    deliver(callback, AccountResult.failure(AccountTexts.errorText(context, error)));
                    return;
                }
                String username = findUsername(account);
                if (username == null || !verifyPassword(username, password)) {
                    deliver(callback, AccountResult.failure(context.getString(R.string.account_login_failed)));
                    return;
                }
                prefs.edit().putString(KEY_SESSION, username).apply();
                updateCurrent();
                deliver(callback, AccountResult.success(current,
                        context.getString(R.string.account_login_success, current.nickname())));
            }
        });
    }

    @Override
    public void register(String usernameRaw, String emailRaw, String codeRaw, String passwordRaw,
                         final Callback callback) {
        final String username = usernameRaw == null ? "" : usernameRaw.trim();
        final String email = AccountRules.normalizeEmail(emailRaw);
        final String code = codeRaw == null ? "" : codeRaw.trim();
        final String password = passwordRaw == null ? "" : passwordRaw;
        post(new Runnable() {
            @Override
            public void run() {
                String error = AccountRules.validateUsername(username);
                if (error == null) error = AccountRules.validateNewPassword(username, password);
                if (error == null) error = AccountRules.validateEmail(email);
                if (error == null) error = AccountRules.validateCode(code);
                if (error != null) {
                    deliver(callback, AccountResult.failure(AccountTexts.errorText(context, error)));
                    return;
                }
                String codeKey = "code." + email;
                String stored = prefs.getString(codeKey, "");
                if (stored == null || stored.isEmpty()) {
                    deliver(callback, AccountResult.failure(context.getString(R.string.account_code_not_sent)));
                    return;
                }
                String[] parts = stored.split("\\|");
                if (parts.length != 2 || !parts[0].equals(code)) {
                    deliver(callback, AccountResult.failure(context.getString(R.string.account_code_wrong)));
                    return;
                }
                long expiresAt;
                try {
                    expiresAt = Long.parseLong(parts[1]);
                } catch (NumberFormatException e) {
                    expiresAt = 0L;
                }
                if (expiresAt < System.currentTimeMillis()) {
                    prefs.edit().remove(codeKey).apply();
                    deliver(callback, AccountResult.failure(context.getString(R.string.account_code_expired)));
                    return;
                }
                String userKey = username.toLowerCase(Locale.US);
                if (userExists(userKey)) {
                    deliver(callback, AccountResult.failure(context.getString(R.string.account_username_taken)));
                    return;
                }
                if (findByEmail(email) != null) {
                    deliver(callback, AccountResult.failure(context.getString(R.string.account_email_taken)));
                    return;
                }
                String salt = randomHex(16);
                String hash = hashPassword(salt, password);
                Set<String> users = new HashSet<String>(prefs.getStringSet(KEY_USERS, Collections.<String>emptySet()));
                users.add(userKey);
                prefs.edit()
                        .putStringSet(KEY_USERS, users)
                        .putString("user." + userKey + ".name", username)
                        .putString("user." + userKey + ".email", email)
                        .putString("user." + userKey + ".salt", salt)
                        .putString("user." + userKey + ".hash", hash)
                        .putString(KEY_SESSION, userKey)
                        .remove(codeKey)
                        .apply();
                updateCurrent();
                deliver(callback, AccountResult.success(current,
                        context.getString(R.string.account_register_success)));
            }
        });
    }

    @Override
    public void logout(final Callback callback) {
        post(new Runnable() {
            @Override
            public void run() {
                prefs.edit().remove(KEY_SESSION).apply();
                updateCurrent();
                deliver(callback, AccountResult.success(current,
                        context.getString(R.string.account_logout_success)));
            }
        });
    }

    private void updateCurrent() {
        current = resolveSession();
        if (listener != null) listener.onAccountChanged(current);
    }

    private void post(Runnable task) {
        mainHandler.postDelayed(task, LATENCY_MS);
    }

    private static void deliver(Callback callback, AccountResult result) {
        if (callback != null) callback.onResult(result);
    }

    private AccountSnapshot resolveSession() {
        String userKey = prefs.getString(KEY_SESSION, "");
        if (userKey == null || userKey.isEmpty() || !userExists(userKey)) {
            return new AccountSnapshot(false, context.getString(R.string.account_nickname_logged_out), "");
        }
        return new AccountSnapshot(true, userField(userKey, "name"), userField(userKey, "email"));
    }

    private boolean userExists(String userKey) {
        return prefs.getStringSet(KEY_USERS, Collections.<String>emptySet()).contains(userKey);
    }

    private String userField(String userKey, String field) {
        String value = prefs.getString("user." + userKey + "." + field, "");
        return value == null ? "" : value;
    }

    private String findUsername(String account) {
        String lower = account.toLowerCase(Locale.US);
        if (userExists(lower)) return lower;
        return findByEmail(lower);
    }

    private String findByEmail(String emailLower) {
        Set<String> users = prefs.getStringSet(KEY_USERS, Collections.<String>emptySet());
        for (String userKey : users) {
            if (emailLower.equals(userField(userKey, "email").toLowerCase(Locale.US))) return userKey;
        }
        return null;
    }

    private boolean verifyPassword(String userKey, String password) {
        String salt = userField(userKey, "salt");
        String hash = userField(userKey, "hash");
        if (salt.isEmpty() || hash.isEmpty()) return false;
        byte[] expected = hash.getBytes(StandardCharsets.UTF_8);
        byte[] actual = hashPassword(salt, password).getBytes(StandardCharsets.UTF_8);
        return MessageDigest.isEqual(expected, actual);
    }

    private static String hashPassword(String salt, String password) {
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            byte[] out = digest.digest((salt + ":" + password).getBytes(StandardCharsets.UTF_8));
            return toHex(out);
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    private String randomHex(int byteCount) {
        byte[] bytes = new byte[byteCount];
        random.nextBytes(bytes);
        return toHex(bytes);
    }

    private static final char[] HEX = "0123456789abcdef".toCharArray();

    private static String toHex(byte[] bytes) {
        StringBuilder sb = new StringBuilder(bytes.length * 2);
        for (int i = 0; i < bytes.length; i++) {
            int value = bytes[i] & 0xff;
            sb.append(HEX[value >>> 4]).append(HEX[value & 0x0f]);
        }
        return sb.toString();
    }
}
