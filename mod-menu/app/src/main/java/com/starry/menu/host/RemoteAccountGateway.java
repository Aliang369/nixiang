package com.starry.menu.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;

import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountResult;
import com.starry.menu.model.AccountRules;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.ui.AccountTexts;

import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;

/** Remote account gateway backed by the Starlight auth service (auth.xgmfyx.cn). */
public final class RemoteAccountGateway implements AccountGateway {
    public interface Listener {
        void onAccountChanged(AccountSnapshot account);
    }

    private static final String PREFS_NAME = "starlight_account";
    private static final String KEY_TOKEN = "session.token";
    private static final String KEY_USER_ID = "account.user_id";
    private static final String KEY_USERNAME = "account.username";
    private static final String KEY_NICKNAME = "account.nickname";
    private static final String KEY_EMAIL = "account.email";
    private static final String KEY_AVATAR_URL = "account.avatar_url";
    private static final String KEY_POINTS = "account.points";
    private static final String KEY_VIP_LEVEL = "account.vip_level";
    private static final String KEY_VIP_NAME = "account.vip_name";
    private static final String KEY_VIP_EXP_DATE = "account.vip_exp_date";
    private static final String KEY_DEVICE_ID = "device_id";
    private static final String KEY_GAME_ID = "auth.game_id";

    private static final String BASE_URL = "https://auth.xgmfyx.cn";
    private static final String ALLOWED_HOST = "auth.xgmfyx.cn";
    private static final String ACCOUNT_LOGIN_PATH = "/v1/auth/account-login";
    private static final String SEND_CODE_PATH = "/v1/auth/send-code";
    private static final String REGISTER_PATH = "/v1/auth/register";
    /** Account login is per game on the auth service; override with prefs key auth.game_id. */
    private static final String DEFAULT_GAME_ID = "starry_self";
    private static final int TIMEOUT_MS = 15000;

    private static final char[] HEX = "0123456789abcdef".toCharArray();

    private final Context context;
    private final SharedPreferences prefs;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final SecureRandom random = new SecureRandom();
    private final ExecutorService executor = Executors.newSingleThreadExecutor(new ThreadFactory() {
        @Override
        public Thread newThread(Runnable runnable) {
            Thread thread = new Thread(runnable, "starlight-account");
            thread.setDaemon(true);
            return thread;
        }
    });
    private final Listener listener;
    private volatile AccountSnapshot current;

    public RemoteAccountGateway(Context context, Listener listener) {
        this.context = context.getApplicationContext();
        com.starry.menu.host.guard.GuardRuntime.init(this.context);
        this.prefs = this.context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        this.listener = listener;
        this.current = loadSnapshot();
    }

    public AccountSnapshot currentSnapshot() {
        return current;
    }

    @Override
    public void sendCode(String emailRaw, final Callback callback) {
        final String email = AccountRules.normalizeEmail(emailRaw);
        String error = AccountRules.validateEmail(email);
        if (error != null) {
            deliver(callback, AccountResult.failure(AccountTexts.errorText(context, error)));
            return;
        }
        executor.execute(new Runnable() {
            @Override
            public void run() {
                ApiResult api;
                try {
                    JSONObject body = new JSONObject();
                    body.put("email", email);
                    api = postApi(SEND_CODE_PATH, body);
                } catch (Exception e) {
                    api = ApiResult.failure(localizeException(e));
                }
                final AccountResult result;
                if (api.ok) {
                    String message = api.message.isEmpty()
                            ? context.getString(R.string.account_code_sent_generic) : api.message;
                    result = AccountResult.success(current, message);
                } else {
                    result = AccountResult.failure(api.message);
                }
                mainHandler.post(new Runnable() {
                    @Override
                    public void run() { deliver(callback, result); }
                });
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
        String error = AccountRules.validateUsername(username);
        if (error == null) error = AccountRules.validateNewPassword(username, password);
        if (error == null) error = AccountRules.validateEmail(email);
        if (error == null) error = AccountRules.validateCode(code);
        if (error != null) {
            deliver(callback, AccountResult.failure(AccountTexts.errorText(context, error)));
            return;
        }
        executor.execute(new Runnable() {
            @Override
            public void run() {
                AccountResult outcome;
                try {
                    JSONObject body = new JSONObject();
                    body.put("username", username);
                    body.put("email", email);
                    body.put("code", code);
                    body.put("password", password);
                    body.put("game_id", resolveGameId());
                    body.put("device_id", deviceId());
                    outcome = performSubmit(REGISTER_PATH, body, true);
                } catch (Exception e) {
                    outcome = AccountResult.failure(localizeException(e));
                }
                final AccountResult result = outcome;
                mainHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        if (result.ok() && result.account() != null) notifyAccountChanged(result.account());
                        deliver(callback, result);
                    }
                });
            }
        });
    }

    @Override
    public void login(String accountRaw, String passwordRaw, final Callback callback) {
        final String account = accountRaw == null ? "" : accountRaw.trim();
        final String password = passwordRaw == null ? "" : passwordRaw;
        String error = AccountRules.validateAccount(account);
        if (error == null) error = AccountRules.validateLoginPassword(password);
        if (error != null) {
            deliver(callback, AccountResult.failure(AccountTexts.errorText(context, error)));
            return;
        }
        executor.execute(new Runnable() {
            @Override
            public void run() {
                AccountResult outcome;
                try {
                    JSONObject body = new JSONObject();
                    body.put("username", account);
                    body.put("password", password);
                    body.put("game_id", resolveGameId());
                    body.put("device_id", deviceId());
                    outcome = performSubmit(ACCOUNT_LOGIN_PATH, body, false);
                } catch (Exception e) {
                    outcome = AccountResult.failure(localizeException(e));
                }
                final AccountResult result = outcome;
                mainHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        if (result.ok() && result.account() != null) notifyAccountChanged(result.account());
                        deliver(callback, result);
                    }
                });
            }
        });
    }

    @Override
    public void logout(final Callback callback) {
        AccountSnapshot signedOut = clearSessionLocal();
        notifyAccountChanged(signedOut);
        deliver(callback, AccountResult.success(signedOut, context.getString(R.string.account_logout_success)));
    }

    /** 服务端已撤销本机会话（其他设备登录/过期）：仅清理本地登录态并通知界面，不再请求服务端。 */
    public void forceLogoutLocal() {
        AccountSnapshot signedOut = clearSessionLocal();
        notifyAccountChanged(signedOut);
    }

    private AccountSnapshot clearSessionLocal() {
        GuardAccountCache.clear(context);
        AccountSnapshot signedOut = loggedOutSnapshot();
        current = signedOut;
        return signedOut;
    }

    /** 账号访问刷新后同步最新积分与 VIP 展示（不改变登录态与其它字段，不触发额外网络）。 */
    public void applyAccessProfile(int points, int vipLevel, String vipName) {
        AccountSnapshot cur = current;
        if (cur == null || !cur.loggedIn()) return;
        int p = Math.max(0, points);
        int lvl = Math.max(0, vipLevel);
        String name = vipName == null ? "" : vipName;
        if (cur.points() == p && cur.vipLevel() == lvl && cur.vipName().equals(name)) return;
        AccountSnapshot next = new AccountSnapshot(true, cur.userId(), cur.username(), cur.nickname(),
                cur.email(), cur.avatarUrl(), p, lvl, name, cur.vipExpDate());
        current = next;
        GuardAccountCache.updateProfile(context, p, lvl, name);
        notifyAccountChanged(next);
    }

    public void shutdown() {
        executor.shutdownNow();
    }

    /** Login and register return the same session envelope; the password is never persisted. */
    private AccountResult performSubmit(String path, JSONObject body, boolean register) {
        ApiResult api = postApi(path, body);
        if (!api.ok) return AccountResult.failure(api.message);
        JSONObject data = api.data;
        JSONObject acc = data == null ? null : data.optJSONObject("account");
        String token = data == null ? "" : optString(data, "token");
        if (data == null || acc == null || token.isEmpty()) {
            return AccountResult.failure(context.getString(R.string.account_error_bad_response));
        }
        AccountSnapshot snapshot = snapshotFrom(acc);
        saveSession(token, snapshot);
        current = snapshot;
        String message = register ? context.getString(R.string.account_register_success)
                : context.getString(R.string.account_login_success, snapshot.nickname());
        return AccountResult.success(snapshot, message);
    }

    private AccountSnapshot snapshotFrom(JSONObject acc) {
        String username = optString(acc, "username");
        String displayName = optString(acc, "display_name");
        if (displayName.isEmpty()) displayName = username;
        return new AccountSnapshot(
                true,
                String.valueOf(acc.optInt("wp_user_id", 0)),
                username,
                displayName,
                optString(acc, "email"),
                optString(acc, "avatar_url"),
                acc.optInt("points", 0),
                acc.optInt("vip_level", 0),
                optString(acc, "vip_name"),
                optString(acc, "vip_exp_date"));
    }

    private void saveSession(String token, AccountSnapshot snapshot) {
        GuardAccountCache.save(context, token, snapshot);
    }

    private AccountSnapshot loadSnapshot() {
        try {
            JSONObject obj = GuardAccountCache.read(context);
            if (obj == null) return loggedOutSnapshot();
            String token = obj.optString("token", "");
            if (token.isEmpty()) return loggedOutSnapshot();
            String username = obj.optString("username", "");
            String nickname = obj.optString("nickname", "");
            if (nickname.isEmpty()) nickname = username;
            if (nickname.isEmpty()) return loggedOutSnapshot();
            return new AccountSnapshot(true,
                    obj.optString("user_id", ""),
                    username,
                    nickname,
                    obj.optString("email", ""),
                    obj.optString("avatar_url", ""),
                    obj.optInt("points", 0),
                    obj.optInt("vip_level", 0),
                    obj.optString("vip_name", ""),
                    obj.optString("vip_exp_date", ""));
        } catch (Throwable t) {
            return loggedOutSnapshot();
        }
    }

    private AccountSnapshot loggedOutSnapshot() {
        return new AccountSnapshot(false, context.getString(R.string.account_nickname_logged_out), "");
    }

    private void notifyAccountChanged(final AccountSnapshot snapshot) {
        if (listener == null) return;
        if (Looper.myLooper() == Looper.getMainLooper()) {
            listener.onAccountChanged(snapshot);
        } else {
            mainHandler.post(new Runnable() {
                @Override
                public void run() {
                    if (listener != null) listener.onAccountChanged(snapshot);
                }
            });
        }
    }

    private void deliver(final Callback callback, final AccountResult result) {
        if (callback == null) return;
        if (Looper.myLooper() == Looper.getMainLooper()) {
            callback.onResult(result);
        } else {
            mainHandler.post(new Runnable() {
                @Override
                public void run() { callback.onResult(result); }
            });
        }
    }

    private ApiResult postApi(String path, JSONObject body) {
        try {
            HttpResult http = postJson(BASE_URL + path, body.toString());
            JSONObject json = parseObject(http.body);
            String message = json == null ? "" : optString(json, "message");
            boolean ok = http.code >= 200 && http.code < 300 && json != null && json.optBoolean("ok", false);
            if (!ok) {
                if (message.isEmpty()) message = fallbackHttpMessage(http.code);
                return ApiResult.failure(message);
            }
            return ApiResult.success(message, json.optJSONObject("data"));
        } catch (Exception e) {
            return ApiResult.failure(localizeException(e));
        }
    }

    private String resolveGameId() {
        String configured = prefs.getString(KEY_GAME_ID, "");
        if (configured != null) {
            configured = configured.trim();
            if (!configured.isEmpty()) return configured;
        }
        return DEFAULT_GAME_ID;
    }

    /** Stable device_id in the shape the auth service accepts: dev_ + 32 or 40 lowercase hex. */
    private String deviceId() {
        String stored = prefs.getString(KEY_DEVICE_ID, "");
        if (isValidDeviceId(stored)) return stored;
        String id = computeSsaidDeviceId();
        if (id == null) id = randomDeviceId();
        prefs.edit().putString(KEY_DEVICE_ID, id).commit();
        return id;
    }

    private String computeSsaidDeviceId() {
        try {
            String raw = Settings.Secure.getString(context.getContentResolver(), Settings.Secure.ANDROID_ID);
            String ssaid = raw == null ? "" : raw.trim().toLowerCase(Locale.US);
            if (!isUsableSsaid(ssaid)) return null;
            String hash = sha256Hex("ver=v5|ssaid=" + ssaid);
            if (hash.length() < 32) return null;
            return "dev_" + hash.substring(0, 32);
        } catch (Throwable t) {
            return null;
        }
    }

    private String randomDeviceId() {
        byte[] bytes = new byte[20];
        random.nextBytes(bytes);
        return "dev_" + toHex(bytes);
    }

    private static boolean isUsableSsaid(String value) {
        if (value.length() != 16) return false;
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return !"9774d56d682e549c".equals(value) && !"0000000000000000".equals(value);
    }

    private static boolean isValidDeviceId(String id) {
        if (id == null) return false;
        if (id.length() != 36 && id.length() != 44) return false;
        if (!id.startsWith("dev_")) return false;
        for (int i = 4; i < id.length(); i++) {
            char c = id.charAt(i);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return true;
    }

    private HttpResult postJson(String urlStr, String bodyJson) throws Exception {
        URL url = new URL(urlStr);
        if (!"https".equalsIgnoreCase(url.getProtocol())
                || !ALLOWED_HOST.equalsIgnoreCase(url.getHost())
                || (url.getPort() != -1 && url.getPort() != 443)) {
            throw new IOException("untrusted endpoint");
        }
        HttpURLConnection conn = null;
        try {
            conn = (HttpURLConnection) url.openConnection();
            conn.setInstanceFollowRedirects(false);
            conn.setConnectTimeout(TIMEOUT_MS);
            conn.setReadTimeout(TIMEOUT_MS);
            conn.setRequestMethod("POST");
            conn.setRequestProperty("Accept", "application/json");
            conn.setRequestProperty("Content-Type", "application/json; charset=utf-8");
            conn.setDoOutput(true);
            byte[] bytes = bodyJson.getBytes(StandardCharsets.UTF_8);
            conn.setFixedLengthStreamingMode(bytes.length);
            OutputStream os = conn.getOutputStream();
            try {
                os.write(bytes);
            } finally {
                try { os.close(); } catch (IOException ignored) { }
            }
            int code = conn.getResponseCode();
            if (code >= 300 && code < 400) return new HttpResult(code, "");
            InputStream stream = code >= 400 ? conn.getErrorStream() : conn.getInputStream();
            return new HttpResult(code, readAll(stream));
        } finally {
            if (conn != null) conn.disconnect();
        }
    }

    private static String readAll(InputStream stream) throws IOException {
        if (stream == null) return "";
        StringBuilder sb = new StringBuilder();
        BufferedReader br = new BufferedReader(new InputStreamReader(stream, StandardCharsets.UTF_8));
        try {
            String line;
            while ((line = br.readLine()) != null) sb.append(line);
        } finally {
            try { br.close(); } catch (IOException ignored) { }
        }
        return sb.toString();
    }

    private static JSONObject parseObject(String raw) {
        if (raw == null || raw.isEmpty()) return null;
        try {
            return new JSONObject(raw);
        } catch (Exception e) {
            return null;
        }
    }

    private static String optString(JSONObject object, String key) {
        if (object == null || object.isNull(key)) return "";
        String value = object.optString(key, "");
        if (value == null || "null".equalsIgnoreCase(value)) return "";
        return value;
    }

    private String fallbackHttpMessage(int code) {
        if (code == 401) return context.getString(R.string.account_login_failed);
        if (code == 429) return context.getString(R.string.account_error_too_many);
        if (code >= 500) return context.getString(R.string.account_error_server, code);
        return context.getString(R.string.account_error_http, code);
    }

    private String localizeException(Exception e) {
        String message = e.getMessage() == null ? "" : e.getMessage();
        String lower = message.toLowerCase(Locale.US);
        if (lower.contains("untrusted endpoint") || lower.contains("cleartext") || lower.contains("plaintext")
                || lower.contains("ssl") || lower.contains("cert") || lower.contains("trust")) {
            return context.getString(R.string.account_error_tls);
        }
        if (lower.contains("timeout") || lower.contains("timed out")) {
            return context.getString(R.string.account_error_timeout);
        }
        return context.getString(R.string.account_error_network);
    }

    private static String sha256Hex(String input) {
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            return toHex(digest.digest(input.getBytes(StandardCharsets.UTF_8)));
        } catch (Exception e) {
            return "";
        }
    }

    private static String toHex(byte[] bytes) {
        StringBuilder sb = new StringBuilder(bytes.length * 2);
        for (int i = 0; i < bytes.length; i++) {
            int value = bytes[i] & 0xff;
            sb.append(HEX[value >>> 4]).append(HEX[value & 0x0f]);
        }
        return sb.toString();
    }

    private static final class ApiResult {
        final boolean ok;
        final String message;
        final JSONObject data;

        private ApiResult(boolean ok, String message, JSONObject data) {
            this.ok = ok;
            this.message = message == null ? "" : message;
            this.data = data;
        }

        static ApiResult success(String message, JSONObject data) {
            return new ApiResult(true, message, data);
        }

        static ApiResult failure(String message) {
            return new ApiResult(false, message, null);
        }
    }

    private static final class HttpResult {
        final int code;
        final String body;

        HttpResult(int code, String body) {
            this.code = code;
            this.body = body == null ? "" : body;
        }
    }
}
