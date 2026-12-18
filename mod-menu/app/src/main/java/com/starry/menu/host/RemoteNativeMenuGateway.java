package com.starry.menu.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.util.Log;
import android.os.Build;
import android.os.Handler;
import android.net.Uri;
import android.os.Looper;
import android.provider.Settings;

import com.starry.menu.model.AccountAccess;
import com.starry.menu.model.Announcement;
import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.FeatureUnlockResult;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuManifestSnapshot;
import com.starry.menu.model.NativeMenuEntitlement;
import com.starry.menu.host.guard.GuardCacheStore;
import com.starry.menu.host.guard.GuardRuntime;

import org.json.JSONArray;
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
import android.util.Base64;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;

/**
 * 原生菜单清单上报 + 按清单版本取放行结果。
 * 启动时上报一次（服务端按内容指纹去重），响应里的 allowed 只作用于当前这份清单快照；
 * 缓存按「本地快照的 sha256」隔离，离线读到的永远是同一版本上次的授权。
 */
public final class RemoteNativeMenuGateway {
    public interface Listener {
        void onEntitlementChanged();
        /** 账号维度功能解锁状态（VIP/定制/积分）刷新后的最新快照。 */
        default void onAccountAccessChanged(AccountAccess access) { }
        /** 服务端开屏 Toast（按返回顺序，只在本进程首次成功拉取时回调）。 */
        default void onStartupToasts(List<String> toasts) { }
        /** 服务端远程公告（新）：成功拉取当前游戏生效公告后回调（空列表也会回调）。 */
        default void onAnnouncementsLoaded(List<Announcement> announcements) { }
        /** 本机会话被服务端判定失效（账号在其他设备登录 / token 过期撤销）：需清理本地登录态。 */
        default void onAccountSessionRevoked() { }
    }

    public interface UnlockCallback {
        void onResult(FeatureUnlockResult result);
    }

    private static final String CACHE_PREFS = "starlight_native_menu";
    private static final String ACCOUNT_PREFS = "starlight_account";
    private static final String TERMS_PREFS = "starlight_terms";
    private static final String KEY_TERMS_JSON = "json";
    private static final String KEY_DEVICE_ID = "device_id";
    private static final String CACHE_PREFIX = "ent.";

    private static final String TAG = "StarryMenuGateway";
    private static final String BASE_URL = "https://auth.xgmfyx.cn";
    private static final String ALLOWED_HOST = "auth.xgmfyx.cn";
    private static final String GUARD_CHALLENGE_PATH = "/v1/guard/challenge";
    private static final String GUARD_SESSION_PATH = "/v1/guard/session";
    private static final String GUARD_CACHE_ENT = "ent.";
    private static final String GUARD_CACHE_TERMS = "terms";
    private static final String REPORT_PATH = "/v1/native-menu/report";
    private static final String PRESENCE_PATH = "/v1/native-menu/presence";
    private static final String ACCOUNT_ACCESS_PATH = "/v1/native-menu/account-access";
    private static final String POINTS_UNLOCK_PATH = "/v1/native-menu/points-unlock";
    private static final String STARTUP_TOASTS_PATH = "/v1/native-menu/startup-toasts";
    private static final String TERMS_PATH = "/v1/native-menu/terms";
    private static final String ANNOUNCEMENTS_PATH = "/v1/native-menu/announcements";
    private static final String KEY_ACCOUNT_TOKEN = "session.token";
    private static final long HEARTBEAT_MS = 5 * 60 * 1000L;
    private static final int TIMEOUT_MS = 15000;
    private static final char[] HEX = "0123456789abcdef".toCharArray();

    private final Context context;
    private final SharedPreferences cachePrefs;
    private final SharedPreferences accountPrefs;
    private final SharedPreferences termsPrefs;
    private final MenuManifest manifest;
    private final String snapshotJson;
    private final String snapshotKey;
    private final String appVersionName;
    private final int appVersionCode;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final SecureRandom random = new SecureRandom();
    private final ExecutorService executor = Executors.newSingleThreadExecutor(new ThreadFactory() {
        @Override
        public Thread newThread(Runnable runnable) {
            Thread thread = new Thread(runnable, "starlight-native-menu");
            thread.setDaemon(true);
            return thread;
        }
    });
    private final Listener listener;
    private final Runnable heartbeatRunnable = new Runnable() {
        @Override
        public void run() {
            if (closed) return;
            try {
                executor.execute(new Runnable() {
                    @Override
                    public void run() {
                        if (closed) return;
                        // 心跳同步刷新放行/停止/规则，避免后台变更后长时间沿用旧 entitlement
                        doReport();
                        doPresence();
                        // 心跳顺带校验账号会话：其他设备登录/会话被撤销时（401）立即清理本机登录态
                        doAccountAccess();
                    }
                });
            } catch (RuntimeException ignored) {
            }
            mainHandler.postDelayed(this, HEARTBEAT_MS);
        }
    };
    private volatile NativeMenuEntitlement entitlement;
    private volatile AccountAccess accountAccess = AccountAccess.none();
    private volatile boolean closed;
    private boolean started;
    private volatile boolean startupToastsLoaded;
    private volatile long guardSessionExpiresAt = 0L;

    public RemoteNativeMenuGateway(Context context, MenuManifest manifest, Listener listener) {
        this.context = context.getApplicationContext();
        GuardRuntime.init(this.context);
        this.manifest = manifest;
        this.listener = listener;
        this.cachePrefs = this.context.getSharedPreferences(CACHE_PREFS, Context.MODE_PRIVATE);
        this.accountPrefs = this.context.getSharedPreferences(ACCOUNT_PREFS, Context.MODE_PRIVATE);
        this.termsPrefs = this.context.getSharedPreferences(TERMS_PREFS, Context.MODE_PRIVATE);
        this.snapshotJson = MenuManifestSnapshot.toJson(manifest);
        this.snapshotKey = MenuManifestSnapshot.sha256Hex(this.snapshotJson);
        this.entitlement = loadCached();
        String name = "";
        int code = 0;
        try {
            PackageInfo info = this.context.getPackageManager().getPackageInfo(this.context.getPackageName(), 0);
            name = info.versionName == null ? "" : info.versionName;
            code = (int) (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P
                    ? info.getLongVersionCode() : info.versionCode);
        } catch (Exception ignored) {
        }
        this.appVersionName = name;
        this.appVersionCode = code;
    }

    public NativeMenuEntitlement currentEntitlement() {
        NativeMenuEntitlement value = entitlement;
        return value == null ? NativeMenuEntitlement.none() : value;
    }

    public boolean isFeatureAllowed(String itemId) {
        return currentEntitlement().allows(itemId);
    }

    /** 后台「停止游戏」总开关：整款游戏所有版本的所有功能都不可用。 */
    public boolean isGameStopped() {
        return currentEntitlement().isGameStopped();
    }

    /** 后台「登录模式」：true=账号登录模式（未登录账号时客户端全部功能禁止使用）。 */
    public boolean isAccountLoginMode() {
        return currentEntitlement().isAccountLoginMode();
    }

    public FeatureRule featureRule(String itemId) {
        return currentEntitlement().featureRule(itemId);
    }

    /** 后台已发布版本中该功能未被勾选放行：客户端按「禁止使用」样式显示，不可操作。 */
    public boolean isFeatureDisabledByPolicy(String itemId) {
        NativeMenuEntitlement ent = currentEntitlement();
        return ent.isApproved() && itemId != null && !ent.policyAllows(itemId);
    }

    /** 当前版本本身不可用（待审核 / 审核未通过 / 已停用）：客户端按类似停止游戏的锁定行显示。 */
    public boolean isVersionBlocked(String itemId) {
        if (itemId == null) return false;
        NativeMenuEntitlement ent = currentEntitlement();
        if (!ent.isGameEnabled() || ent.isApproved()) return false;
        String status = ent.status();
        return NativeMenuEntitlement.STATUS_PENDING.equals(status)
                || NativeMenuEntitlement.STATUS_REJECTED.equals(status)
                || NativeMenuEntitlement.STATUS_RETIRED.equals(status);
    }

    /** 版本不可用锁定行右侧按钮文案：版本停用 / 审核未通过 / 等待后台审核。 */
    public String versionBlockLabel() {
        String status = currentEntitlement().status();
        if (NativeMenuEntitlement.STATUS_RETIRED.equals(status)) {
            return context.getString(R.string.native_menu_version_stopped);
        }
        if (NativeMenuEntitlement.STATUS_REJECTED.equals(status)) {
            return context.getString(R.string.native_menu_review_rejected);
        }
        if (NativeMenuEntitlement.STATUS_PENDING.equals(status)) {
            return context.getString(R.string.native_menu_pending_review);
        }
        return context.getString(R.string.native_menu_not_authorized);
    }

    /** 当前登录账号的功能解锁状态；未拉取/未登录/离线时为 none（非免费功能一律锁定）。 */
    public AccountAccess currentAccess() {
        AccountAccess value = accountAccess;
        return value == null ? AccountAccess.none() : value;
    }

    /** 功能被门控时展示给用户的短原因；空串表示已放行。 */
    public String blockedReasonFor(String itemId) {
        NativeMenuEntitlement value = currentEntitlement();
        if (!value.isGameEnabled()) return context.getString(R.string.native_menu_game_stopped);
        if (value.allows(itemId)) return "";
        String status = value.status();
        if (NativeMenuEntitlement.STATUS_PENDING.equals(status)) {
            return context.getString(R.string.native_menu_pending_review);
        }
        if (NativeMenuEntitlement.STATUS_REJECTED.equals(status)) {
            return context.getString(R.string.native_menu_review_rejected);
        }
        if (NativeMenuEntitlement.STATUS_RETIRED.equals(status)) {
            return context.getString(R.string.native_menu_version_retired);
        }
        if (NativeMenuEntitlement.STATUS_APPROVED.equals(status)) {
            return context.getString(R.string.native_menu_feature_not_allowed);
        }
        return context.getString(R.string.native_menu_not_authorized);
    }

    /** 启动时调用：立即报一次，并每 5 分钟在线心跳一次。 */
    public void start() {
        if (closed || started) return;
        started = true;
        refreshAsync();
        mainHandler.postDelayed(heartbeatRunnable, HEARTBEAT_MS);
    }

    /** 启动 / 每次打开菜单时触发一次（单线程串行，不会并发重复上报）。 */
    public void refreshAsync() {
        if (closed) return;
        try {
            executor.execute(new Runnable() {
                @Override
                public void run() {
                    if (!closed) {
                        doReport();
                        doAccountAccess();
                        doPresence();
                        doFetchTerms();
                        doFetchAnnouncements();
                        if (!startupToastsLoaded) doFetchStartupToasts();
                    }
                }
            });
        } catch (RuntimeException ignored) {
        }
    }

    /** 账号登录/退出后立即刷新账号维度解锁状态（VIP/定制/积分）。 */
    public void refreshAccountAccessAsync() {
        if (closed) return;
        try {
            executor.execute(new Runnable() {
                @Override
                public void run() {
                    if (!closed) doAccountAccess();
                }
            });
        } catch (RuntimeException ignored) {
        }
    }

    /** 账号登录/退出后立即刷新身份（不等 5 分钟心跳）。 */
    public void refreshPresenceAsync() {
        if (closed) return;
        try {
            executor.execute(new Runnable() {
                @Override
                public void run() {
                    if (!closed) doPresence();
                }
            });
        } catch (RuntimeException ignored) {
        }
    }

    private void doPresence() {
        try {
            JSONObject body = new JSONObject();
            body.put("game_id", manifest.gameId());
            body.put("device_id", deviceId());
            String token = GuardAccountCache.token(context);
            body.put("token", token == null ? "" : token);
            body.put("app_version_name", appVersionName);
            body.put("app_version_code", appVersionCode);
            String fp = currentEntitlement().fingerprint();
            if (fp != null && !fp.isEmpty()) body.put("manifest_fingerprint", fp);
            postJson(BASE_URL + PRESENCE_PATH, body.toString());
        } catch (Throwable ignored) {
            // 数据上报失败不影响菜单使用；下一个 5 分钟心跳再试
        }
    }

    /** 后台「开屏 Toast」：/v1/native-menu/startup-toasts，成功一次后本进程不再拉取。 */
    private void doFetchStartupToasts() {
        try {
            String url = BASE_URL + STARTUP_TOASTS_PATH + "?game_id=" + Uri.encode(manifest.gameId());
            HttpResult http = getJson(url);
            JSONObject json = parseObject(http.body);
            if (http.code < 200 || http.code >= 300 || json == null || !json.optBoolean("ok", false)) return;
            JSONObject data = json.optJSONObject("data");
            JSONArray arr = data == null ? null : data.optJSONArray("startup_toasts");
            final ArrayList<String> texts = new ArrayList<String>();
            if (arr != null) {
                for (int i = 0; i < arr.length(); i++) {
                    JSONObject t = arr.optJSONObject(i);
                    if (t == null) continue;
                    String content = t.optString("content", "").trim();
                    if (!content.isEmpty()) texts.add(content);
                }
            }
            startupToastsLoaded = true;
            mainHandler.post(new Runnable() {
                @Override
                public void run() {
                    if (!closed && listener != null) listener.onStartupToasts(texts);
                }
            });
        } catch (Throwable ignored) {
            // 网络失败：保持未加载，下次 refreshAsync（下次开菜单）再试
        }
    }

    private void doReport() {
        try {
            JSONObject body = new JSONObject();
            body.put("game_id", manifest.gameId());
            body.put("device_id", deviceId());
            body.put("app_version_name", appVersionName);
            body.put("app_version_code", appVersionCode);
            body.put("manifest", new JSONObject(snapshotJson));
            HttpResult http = postJson(BASE_URL + REPORT_PATH, body.toString());
            JSONObject json = parseObject(http.body);
            if (http.code >= 200 && http.code < 300 && json != null && json.optBoolean("ok", false)) {
                JSONObject data = json.optJSONObject("data");
                if (data != null) applyServerData(data);
            }
        } catch (Throwable ignored) {
            // 离线/网络失败保留上次缓存（按清单快照隔离）；无缓存则保持未授权状态
        }
    }

    private void applyServerData(JSONObject data) {
        Set<String> allowed = new LinkedHashSet<String>();
        JSONArray arr = data.optJSONArray("allowed");
        if (arr != null) {
            for (int i = 0; i < arr.length(); i++) {
                String id = arr.optString(i, "");
                if (!id.isEmpty()) allowed.add(id);
            }
        }
        NativeMenuEntitlement next = new NativeMenuEntitlement(
                optString(data, "fingerprint"),
                optString(data, "status", NativeMenuEntitlement.STATUS_UNKNOWN),
                optString(data, "version_label"),
                allowed,
                data.optBoolean("game_enabled", true),
                optString(data, "auth_mode", NativeMenuEntitlement.AUTH_MODE_OPEN),
                parseRules(data.optJSONObject("feature_rules")));
        NativeMenuEntitlement prev = entitlement;
        entitlement = next;
        // 清单/规则变化后，旧账号的 VIP/定制/积分放行快照立即失效，等待新 account-access 再恢复。
        if (prev == null || !prev.fingerprint().equals(next.fingerprint())
                || !sameRules(prev.featureRules(), next.featureRules())) {
            accountAccess = AccountAccess.none();
        }
        storeCached(next);
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                if (!closed && listener != null) listener.onEntitlementChanged();
            }
        });
    }

    private NativeMenuEntitlement loadCached() {
        String raw = GuardCacheStore.readString(context, GUARD_CACHE_ENT + snapshotKey);
        if (raw == null || raw.isEmpty()) return NativeMenuEntitlement.none();
        try {
            JSONObject obj = new JSONObject(raw);
            Set<String> allowed = new LinkedHashSet<String>();
            JSONArray arr = obj.optJSONArray("allowed");
            if (arr != null) {
                for (int i = 0; i < arr.length(); i++) {
                    String id = arr.optString(i, "");
                    if (!id.isEmpty()) allowed.add(id);
                }
            }
            return new NativeMenuEntitlement(optString(obj, "fingerprint"),
                    optString(obj, "status", NativeMenuEntitlement.STATUS_UNKNOWN),
                    optString(obj, "version_label"), allowed, obj.optBoolean("game_enabled", true),
                    optString(obj, "auth_mode", NativeMenuEntitlement.AUTH_MODE_OPEN),
                    parseRules(obj.optJSONObject("feature_rules")));
        } catch (Exception e) {
            return NativeMenuEntitlement.none();
        }
    }

    private void storeCached(NativeMenuEntitlement value) {
        try {
            JSONObject obj = new JSONObject();
            obj.put("fingerprint", value.fingerprint());
            obj.put("status", value.status());
            obj.put("version_label", value.versionLabel());
            JSONArray arr = new JSONArray();
            for (String id : value.allowed()) arr.put(id);
            obj.put("allowed", arr);
            obj.put("game_enabled", value.isGameEnabled());
            obj.put("auth_mode", value.authMode());
            obj.put("feature_rules", rulesToJson(value.featureRules()));
            GuardCacheStore.writeString(context, GUARD_CACHE_ENT + snapshotKey, obj.toString());
            cachePrefs.edit().remove(CACHE_PREFIX + snapshotKey).clear().apply();
        } catch (Exception ignored) {
        }
    }

    private static Map<String, FeatureRule> parseRules(JSONObject obj) {
        Map<String, FeatureRule> out = new LinkedHashMap<String, FeatureRule>();
        if (obj == null) return out;
        try {
            Iterator<String> it = obj.keys();
            while (it.hasNext()) {
                String key = it.next();
                JSONObject ro = obj.optJSONObject(key);
                if (ro == null) continue;
                String type = optString(ro, "type", FeatureRule.TYPE_FREE);
                FeatureRule rule;
                if (FeatureRule.TYPE_VIP.equals(type)) {
                    rule = FeatureRule.vip(ro.optInt("vip_level", 0), optString(ro, "vip_name"));
                } else if (FeatureRule.TYPE_CUSTOM.equals(type)) {
                    rule = FeatureRule.custom();
                } else if (FeatureRule.TYPE_POINTS.equals(type)) {
                    rule = FeatureRule.points(ro.optInt("points_cost", 0),
                            optString(ro, "points_mode", FeatureRule.MODE_DAY));
                } else {
                    rule = FeatureRule.free();
                }
                if (!rule.isFree()) out.put(key, rule);
            }
        } catch (Exception ignored) {
        }
        return out;
    }

    private static boolean sameRules(Map<String, FeatureRule> a, Map<String, FeatureRule> b) {
        if (a == b) return true;
        if (a == null || b == null || a.size() != b.size()) return false;
        for (Map.Entry<String, FeatureRule> e : a.entrySet()) {
            FeatureRule x = e.getValue();
            FeatureRule y = b.get(e.getKey());
            if (y == null || x == null) return false;
            if (!x.type().equals(y.type()) || x.vipLevel() != y.vipLevel()
                    || !x.vipName().equals(y.vipName()) || x.pointsCost() != y.pointsCost()
                    || !x.pointsMode().equals(y.pointsMode())) return false;
        }
        return true;
    }

    private static JSONObject rulesToJson(Map<String, FeatureRule> rules) {
        JSONObject out = new JSONObject();
        if (rules == null) return out;
        try {
            for (Map.Entry<String, FeatureRule> e : rules.entrySet()) {
                FeatureRule rule = e.getValue();
                if (e.getKey() == null || rule == null || rule.isFree()) continue;
                JSONObject ro = new JSONObject();
                ro.put("type", rule.type());
                if (rule.isVip()) {
                    ro.put("vip_level", rule.vipLevel());
                    ro.put("vip_name", rule.vipName());
                } else if (rule.isPoints()) {
                    ro.put("points_cost", rule.pointsCost());
                    ro.put("points_mode", rule.pointsMode());
                }
                out.put(e.getKey(), ro);
            }
        } catch (Exception ignored) {
        }
        return out;
    }

    /** 拉取当前登录账号的功能解锁状态（VIP 等级 / 定制命中 / 积分解锁 + 实时积分）。 */
    private void doAccountAccess() {
        try {
            String token = GuardAccountCache.token(context);
            if (token == null || token.isEmpty()) {
                setAccountAccess(AccountAccess.none());
                return;
            }
            String fp = currentEntitlement().fingerprint();
            if (fp == null || fp.isEmpty()) return;
            JSONObject body = new JSONObject();
            body.put("game_id", manifest.gameId());
            body.put("fingerprint", fp);
            body.put("device_id", deviceId());
            body.put("token", token);
            HttpResult http = postJson(BASE_URL + ACCOUNT_ACCESS_PATH, body.toString());
            JSONObject json = parseObject(http.body);
            if (http.code >= 200 && http.code < 300 && json != null && json.optBoolean("ok", false)) {
                setAccountAccess(parseAccess(json.optJSONObject("data")));
            } else if (http.code == 401) {
                setAccountAccess(AccountAccess.none());
                postAccountSessionRevoked();
            }
        } catch (Throwable ignored) {
            // 离线/网络失败保留上次状态；下次打开菜单或账号切换会再拉
        }
    }

    private AccountAccess parseAccess(JSONObject data) {
        if (data == null) return AccountAccess.none();
        Map<String, Boolean> granted = new LinkedHashMap<String, Boolean>();
        Map<String, String> expires = new LinkedHashMap<String, String>();
        JSONObject feats = data.optJSONObject("features");
        if (feats != null) {
            try {
                Iterator<String> it = feats.keys();
                while (it.hasNext()) {
                    String key = it.next();
                    JSONObject fo = feats.optJSONObject(key);
                    if (fo == null) continue;
                    granted.put(key, Boolean.valueOf(fo.optBoolean("ok", false)));
                    String exp = optString(fo, "expires_at");
                    if (!exp.isEmpty()) expires.put(key, exp);
                }
            } catch (Exception ignored) {
            }
        }
        return AccountAccess.of(data.optInt("points", 0), data.optInt("vip_level", 0),
                optString(data, "vip_name"), granted, expires);
    }

    private void setAccountAccess(final AccountAccess access) {
        final AccountAccess next = access == null ? AccountAccess.none() : access;
        accountAccess = next;
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                if (closed) return;
                if (listener != null) listener.onAccountAccessChanged(next);
                if (listener != null) listener.onEntitlementChanged();
            }
        });
    }

    /** 积分解锁：服务端扣社区积分并返回最新解锁状态；回调在主线程。 */
    public void purchasePointsUnlock(final String itemId, final UnlockCallback callback) {
        if (closed) {
            if (callback != null) callback.onResult(FeatureUnlockResult.failure(""));
            return;
        }
        try {
            executor.execute(new Runnable() {
                @Override
                public void run() {
                    FeatureUnlockResult result;
                    try {
                        result = doPointsUnlock(itemId);
                    } catch (Throwable t) {
                        result = FeatureUnlockResult.failure("");
                    }
                    final FeatureUnlockResult out = result;
                    mainHandler.post(new Runnable() {
                        @Override
                        public void run() {
                            if (!closed && callback != null) callback.onResult(out);
                        }
                    });
                }
            });
        } catch (RuntimeException e) {
            if (callback != null) callback.onResult(FeatureUnlockResult.failure(""));
        }
    }

    private FeatureUnlockResult doPointsUnlock(String itemId) throws Exception {
        String token = GuardAccountCache.token(context);
        if (token == null || token.isEmpty()) return FeatureUnlockResult.failure("");
        String fp = currentEntitlement().fingerprint();
        if (fp == null || fp.isEmpty()) return FeatureUnlockResult.failure("");
        JSONObject body = new JSONObject();
        body.put("game_id", manifest.gameId());
        body.put("fingerprint", fp);
        body.put("device_id", deviceId());
        body.put("token", token);
        body.put("feature_key", itemId);
        HttpResult http = postJson(BASE_URL + POINTS_UNLOCK_PATH, body.toString());
        JSONObject json = parseObject(http.body);
        if (http.code >= 200 && http.code < 300 && json != null && json.optBoolean("ok", false)) {
            JSONObject data = json.optJSONObject("data");
            if (data != null) {
                AccountAccess access = parseAccess(data.optJSONObject("access"));
                setAccountAccess(access);
                int cost = data.optInt("cost", 0);
                boolean already = data.optBoolean("already_unlocked", false);
                int points = access.isValid() ? access.points() : currentAccess().points();
                String mode = optString(data, "unlock_mode", FeatureRule.MODE_DAY);
                String message;
                if (already) {
                    message = context.getString(R.string.native_menu_points_already_unlocked);
                } else if (FeatureRule.MODE_PERMANENT.equals(mode)) {
                    message = context.getString(R.string.native_menu_points_unlock_ok_permanent, cost, points);
                } else {
                    message = context.getString(R.string.native_menu_points_unlock_ok_day, cost, points);
                }
                return FeatureUnlockResult.success(message, points, already);
            }
        }
        if (http.code == 401) postAccountSessionRevoked();
        String message = "";
        if (json != null) message = optString(json, "message");
        if (message.isEmpty() && http.code != 0) {
            message = context.getString(R.string.account_error_http, http.code);
        }
        return FeatureUnlockResult.failure(message);
    }

    private void postAccountSessionRevoked() {
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                if (!closed && listener != null) listener.onAccountSessionRevoked();
            }
        });
    }

    /** 拉取后台「使用条款」配置并缓存到 starlight_terms（离线沿用上次成功缓存/本地默认）。 */
    private void doFetchTerms() {
        try {
            HttpResult http = getJson(BASE_URL + TERMS_PATH);
            JSONObject json = parseObject(http.body);
            if (http.code < 200 || http.code >= 300 || json == null || !json.optBoolean("ok", false)) return;
            JSONObject data = json.optJSONObject("data");
            if (data != null) {
                GuardCacheStore.writeString(context, GUARD_CACHE_TERMS, data.toString());
                termsPrefs.edit().clear().apply();
            }
        } catch (Throwable ignored) {
        }
    }

    /** 拉取后台「远程公告（新）」：服务端已按北京时间/范围/排序筛好；失败不缓存、不回调。 */
    private void doFetchAnnouncements() {
        try {
            String url = BASE_URL + ANNOUNCEMENTS_PATH + "?game_id=" + Uri.encode(manifest.gameId());
            HttpResult http = getJson(url);
            JSONObject json = parseObject(http.body);
            if (http.code < 200 || http.code >= 300 || json == null || !json.optBoolean("ok", false)) return;
            JSONObject data = json.optJSONObject("data");
            JSONArray arr = data == null ? null : data.optJSONArray("announcements");
            final ArrayList<Announcement> list = new ArrayList<Announcement>();
            if (arr != null) {
                for (int i = 0; i < arr.length(); i++) {
                    JSONObject a = arr.optJSONObject(i);
                    if (a == null) continue;
                    String title = a.optString("title", "");
                    String content = a.optString("content", "");
                    if (title.trim().isEmpty() && content.trim().isEmpty()) continue;
                    list.add(new Announcement(
                            a.optInt("id", 0),
                            title,
                            content,
                            optString(a, "popup_mode", Announcement.POPUP_EVERY_OPEN),
                            Math.max(0, a.optInt("countdown_seconds", 0))));
                }
            }
            mainHandler.post(new Runnable() {
                @Override
                public void run() {
                    if (!closed && listener != null) listener.onAnnouncementsLoaded(list);
                }
            });
        } catch (Throwable ignored) {
            // 离线/网络失败：不弹公告蒙版，菜单正常使用；下次打开菜单再拉
        }
    }

    private String deviceId() {
        String stored = accountPrefs.getString(KEY_DEVICE_ID, "");
        if (isValidDeviceId(stored)) return stored;
        String id = computeSsaidDeviceId();
        if (id == null) id = randomDeviceId();
        accountPrefs.edit().putString(KEY_DEVICE_ID, id).commit();
        return id;
    }

    private String computeSsaidDeviceId() {
        try {
            String raw = Settings.Secure.getString(context.getContentResolver(), Settings.Secure.ANDROID_ID);
            String ssaid = raw == null ? "" : raw.trim().toLowerCase(Locale.US);
            if (!isUsableSsaid(ssaid)) return null;
            String hash = MenuManifestSnapshot.sha256Hex("ver=v5|ssaid=" + ssaid);
            if (hash.length() < 32) return null;
            return "dev_" + hash.substring(0, 32);
        } catch (Throwable t) {
            return null;
        }
    }

    private String randomDeviceId() {
        byte[] bytes = new byte[20];
        random.nextBytes(bytes);
        StringBuilder sb = new StringBuilder("dev_");
        for (int i = 0; i < bytes.length; i++) {
            int v = bytes[i] & 0xff;
            sb.append(HEX[v >>> 4]).append(HEX[v & 0x0f]);
        }
        return sb.toString();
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

    private synchronized boolean ensureGuardSession() {
        if (!GuardRuntime.isAvailable()) return false;
        long now = System.currentTimeMillis();
        if (GuardRuntime.sessionId() != null && !GuardRuntime.sessionId().isEmpty()
                && guardSessionExpiresAt > now + 5000L) {
            return true;
        }
        try {
            JSONObject body = new JSONObject();
            body.put("core_build_id", GuardRuntime.coreBuildId());
            body.put("device_id", GuardRuntime.deviceId());
            body.put("install_id", GuardRuntime.installId());
            body.put("client_nonce", randomHex(16));
            body.put("host_cert_sha256", GuardRuntime.hostCertSha256());
            HttpResult ch = postJsonInternal(BASE_URL + GUARD_CHALLENGE_PATH, body.toString(), false);
            JSONObject cj = parseObject(ch.body);
            if (ch.code < 200 || ch.code >= 300 || cj == null || !cj.optBoolean("ok", false)) {
                handleGuardFailure(ch.code, ch.body);
                return false;
            }
            JSONObject cd = cj.optJSONObject("data");
            if (cd == null) return false;
            String challenge = cd.optString("challenge", "");
            String serverNonce = cd.optString("server_nonce", "");
            if (challenge.isEmpty() || serverNonce.isEmpty()) return false;
            String proof = GuardRuntime.beginHandshake(challenge, serverNonce);
            if (proof == null || proof.isEmpty()) return false;
            JSONObject sb = new JSONObject();
            sb.put("core_build_id", GuardRuntime.coreBuildId());
            sb.put("device_id", GuardRuntime.deviceId());
            sb.put("install_id", GuardRuntime.installId());
            sb.put("challenge", challenge);
            sb.put("server_nonce", serverNonce);
            sb.put("proof", proof);
            sb.put("host_cert_sha256", GuardRuntime.hostCertSha256());
            HttpResult sr = postJsonInternal(BASE_URL + GUARD_SESSION_PATH, sb.toString(), false);
            JSONObject sj = parseObject(sr.body);
            if (sr.code < 200 || sr.code >= 300 || sj == null || !sj.optBoolean("ok", false)) {
                handleGuardFailure(sr.code, sr.body);
                return false;
            }
            JSONObject sd = sj.optJSONObject("data");
            if (sd == null) return false;
            String sid = sd.optString("session_id", "");
            if (!GuardRuntime.activateSession(sid)) return false;
            guardSessionExpiresAt = now + 10L * 60L * 60L * 1000L;
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    private static String pathAndQuery(URL url) {
        String p = url.getPath() == null ? "/" : url.getPath();
        String q = url.getQuery();
        return (q == null || q.isEmpty()) ? p : (p + "?" + q);
    }

    private String randomHex(int bytes) {
        byte[] b = new byte[bytes];
        random.nextBytes(b);
        StringBuilder sb = new StringBuilder(bytes * 2);
        for (byte x : b) {
            int v = x & 0xff;
            sb.append(HEX[v >>> 4]).append(HEX[v & 0x0f]);
        }
        return sb.toString();
    }

    private static String sha256HexBytes(byte[] data) {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(data == null ? new byte[0] : data);
            StringBuilder sb = new StringBuilder(digest.length * 2);
            for (byte x : digest) {
                int v = x & 0xff;
                sb.append(HEX[v >>> 4]).append(HEX[v & 0x0f]);
            }
            return sb.toString();
        } catch (Exception e) {
            return MenuManifestSnapshot.sha256Hex(data == null ? "" : new String(data, StandardCharsets.UTF_8));
        }
    }

    private void addGuardHeaders(HttpURLConnection conn, String method, String fullPath, byte[] bodyBytes) {
        try {
            if (!ensureGuardSession()) return;
            String ts = String.valueOf(System.currentTimeMillis());
            String nonce = randomHex(16);
            String sig = GuardRuntime.signRequest(method, fullPath, ts, nonce, sha256HexBytes(bodyBytes));
            if (sig == null || sig.isEmpty()) return;
            conn.setRequestProperty("X-Core-Id", GuardRuntime.coreBuildId());
            conn.setRequestProperty("X-Core-Build", GuardRuntime.coreVersion());
            conn.setRequestProperty("X-Device-Id", GuardRuntime.deviceId());
            conn.setRequestProperty("X-Guard-Session", GuardRuntime.sessionId());
            conn.setRequestProperty("X-Timestamp", ts);
            conn.setRequestProperty("X-Nonce", nonce);
            conn.setRequestProperty("X-Signature", sig);
        } catch (Throwable ignored) {
        }
    }

    private static String apiErrorMessage(String raw) {
        JSONObject obj = parseObject(raw);
        if (obj == null) return "";
        String msg = optString(obj, "message");
        if (msg.isEmpty()) msg = optString(obj, "detail");
        return msg == null ? "" : msg.trim();
    }

    private static boolean isGuardBlockMessage(String msg) {
        return "guard_required".equals(msg)
                || "guard_invalid".equals(msg)
                || "core_revoked".equals(msg)
                || "core_unknown".equals(msg)
                || "core_version_too_low".equals(msg)
                || "host_cert_mismatch".equals(msg)
                || "invalid_proof".equals(msg)
                || "guard_replay".equals(msg);
    }

    private void handleGuardFailure(int code, String raw) {
        if (code != 401 && code != 403) return;
        guardSessionExpiresAt = 0L;
        String msg = apiErrorMessage(raw);
        if (isGuardBlockMessage(msg)) {
            applyGuardBlocked(msg);
        }
    }

    /** 服务端判定核心被撤销/拦截：把当前菜单直接置为全部「禁止使用」，并写入加密缓存保持到下次在线恢复。 */
    private void applyGuardBlocked(String reason) {
        try {
            NativeMenuEntitlement cur = currentEntitlement();
            if (!cur.isGameEnabled() && cur.isApproved() && cur.allowed().isEmpty()) return;
            Set<String> empty = new LinkedHashSet<String>();
            NativeMenuEntitlement next = new NativeMenuEntitlement(
                    cur.fingerprint(), NativeMenuEntitlement.STATUS_APPROVED, cur.versionLabel(),
                    empty, false, NativeMenuEntitlement.AUTH_MODE_OPEN, null);
            entitlement = next;
            storeCached(next);
            Log.w(TAG, "guard rejected, menu forced forbidden: " + reason);
            mainHandler.post(new Runnable() {
                @Override
                public void run() {
                    if (!closed && listener != null) listener.onEntitlementChanged();
                }
            });
        } catch (Throwable ignored) {
        }
    }

    private String decryptResponseIfNeeded(String raw) {
        if (raw == null || raw.isEmpty()) return raw;
        try {
            JSONObject obj = new JSONObject(raw);
            if (obj.optInt("guard_enc", 0) != 1) return raw;
            String nonce = obj.optString("nonce", "");
            String ct = obj.optString("ct", "");
            String tag = obj.optString("tag", "");
            if (nonce.isEmpty() || ct.isEmpty() || tag.isEmpty()) return "";
            byte[] ctBytes = Base64.decode(ct, Base64.DEFAULT);
            byte[] plain = GuardRuntime.decryptResponse(nonce, ctBytes, tag);
            if (plain == null) return "";
            return new String(plain, StandardCharsets.UTF_8);
        } catch (Throwable t) {
            return raw;
        }
    }

    private HttpResult postJson(String urlStr, String bodyJson) throws Exception {
        return postJsonInternal(urlStr, bodyJson, true);
    }

    private HttpResult postJsonInternal(String urlStr, String bodyJson, boolean guarded) throws Exception {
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
            if (guarded) addGuardHeaders(conn, "POST", pathAndQuery(url), bytes);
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
            String raw = readAll(stream);
            if (guarded) {
                handleGuardFailure(code, raw);
                String plain = decryptResponseIfNeeded(raw);
                if (plain == null || plain.isEmpty()) {
                    return new HttpResult(code, raw);
                }
                raw = plain;
            }
            return new HttpResult(code, raw);
        } finally {
            if (conn != null) conn.disconnect();
        }
    }

    private HttpResult getJson(String urlStr) throws Exception {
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
            conn.setRequestMethod("GET");
            conn.setRequestProperty("Accept", "application/json");
            addGuardHeaders(conn, "GET", pathAndQuery(url), new byte[0]);
            int code = conn.getResponseCode();
            if (code >= 300 && code < 400) return new HttpResult(code, "");
            InputStream stream = code >= 400 ? conn.getErrorStream() : conn.getInputStream();
            String raw = readAll(stream);
            handleGuardFailure(code, raw);
            String plain = decryptResponseIfNeeded(raw);
            if (plain == null || plain.isEmpty()) {
                return new HttpResult(code, raw);
            }
            return new HttpResult(code, plain);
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
        return optString(object, key, "");
    }

    private static String optString(JSONObject object, String key, String fallback) {
        if (object == null || object.isNull(key)) return fallback;
        String value = object.optString(key, "");
        if (value == null || "null".equalsIgnoreCase(value) || value.isEmpty()) return fallback;
        return value;
    }

    public void shutdown() {
        closed = true;
        mainHandler.removeCallbacksAndMessages(null);
        executor.shutdownNow();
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
