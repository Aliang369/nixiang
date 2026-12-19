package com.starry.menu.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;

import com.starry.menu.model.AccountAccess;
import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.Announcement;
import com.starry.menu.model.Capabilities;
import com.starry.menu.model.ErrorCode;
import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.FeatureUnlockResult;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.ItemSnapshot;
import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuOption;
import com.starry.menu.model.MenuState;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.host.guard.GuardCacheStore;

import org.json.JSONArray;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Local host that persists configuration and UI preferences; reports the game link honestly. */
public final class LocalMenuHost implements MenuHost {
    public interface StartupToastListener {
        void onStartupToasts(List<String> toasts);
    }

    private static final String PREFS_NAME = "starlight_menu_state";
    private static final String KEY_PREFIX = "v:";
    private static final String GUARD_CACHE_ANNOUNCEMENTS_SEEN = "announcements_seen";

    private final Context context;
    private final MenuManifest manifest;
    private final SharedPreferences prefs;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final List<Listener> listeners = new ArrayList<Listener>();
    private StartupToastListener startupToastListener;
    private MenuHost.AnnouncementListener announcementListener;
    private final List<Announcement> announcements = new ArrayList<Announcement>();
    private final Set<Integer> seenAnnouncements = new HashSet<Integer>();
    private boolean announcementsLoaded;
    private final Map<String, Object> values = new LinkedHashMap<String, Object>();
    private final HostInfo hostInfo;
    private final RemoteAccountGateway accountGateway;
    private final RemoteNativeMenuGateway nativeMenuGateway;
    private AccountSnapshot account;
    private long revision = 1L;
    private boolean closed;
    private boolean applyingAccessProfile;

    public LocalMenuHost(Context context) {
        this.context = context.getApplicationContext();
        this.manifest = StarlightCatalog.build(this.context);
        // 账号会话按 game_id 隔离：登录/账号接口必须与菜单清单使用同一个 gameId，
        // 否则登录成功后 account-access 会因 game_id 不匹配返回 401，被误判为“其他设备登录”。
        this.context.getSharedPreferences("starlight_account", Context.MODE_PRIVATE)
                .edit().putString("auth.game_id", this.manifest.gameId()).commit();
        this.prefs = this.context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        this.hostInfo = new HostInfo("local", Arrays.asList(
                Capabilities.STATE_READ,
                Capabilities.STATE_EVENTS,
                Capabilities.ACTION_INVOKE,
                Capabilities.SETTINGS_PERSIST));
        this.accountGateway = new RemoteAccountGateway(this.context, new RemoteAccountGateway.Listener() {
            @Override
            public void onAccountChanged(AccountSnapshot snapshot) {
                account = snapshot;
                if (nativeMenuGateway != null) {
                    nativeMenuGateway.refreshPresenceAsync();
                    if (!applyingAccessProfile) nativeMenuGateway.refreshAsync();
                }
                List<Listener> copy = new ArrayList<Listener>(listeners);
                for (int i = 0; i < copy.size(); i++) {
                    copy.get(i).onAccountChanged(snapshot);
                }
                // 账号登录/退出会改变登录门与功能规则，必须重新下发有效状态。
                notifyState();
            }
        });
        this.account = this.accountGateway.currentSnapshot();
        this.nativeMenuGateway = new RemoteNativeMenuGateway(this.context, this.manifest,
                new RemoteNativeMenuGateway.Listener() {
                    @Override
                    public void onEntitlementChanged() {
                        notifyState();
                    }

                    @Override
                    public void onAccountAccessChanged(AccountAccess access) {
                        if (access != null && access.isValid() && account != null && account.loggedIn()) {
                            applyingAccessProfile = true;
                            try {
                                accountGateway.applyAccessProfile(access.points(), access.vipLevel(), access.vipName());
                            } finally {
                                applyingAccessProfile = false;
                            }
                        }
                    }

                    @Override
                    public void onAccountSessionRevoked() {
                        if (closed) return;
                        AccountSnapshot before = account;
                        if (before == null || !before.loggedIn()) return;
                        accountGateway.forceLogoutLocal();
                        Toast.makeText(context, context.getString(R.string.account_session_revoked),
                                Toast.LENGTH_LONG).show();
                    }

                    @Override
                    public void onStartupToasts(List<String> toasts) {
                        if (startupToastListener != null) startupToastListener.onStartupToasts(toasts);
                    }

                    @Override
                    public void onAnnouncementsLoaded(List<Announcement> loaded) {
                        announcements.clear();
                        if (loaded != null) announcements.addAll(loaded);
                        announcementsLoaded = true;
                        if (announcementListener != null) announcementListener.onAnnouncementsChanged();
                    }
                });
        loadSeenAnnouncements();
        loadValues();
        this.nativeMenuGateway.start();
    }

    private void loadValues() {
        List<MenuItem> items = manifest.allItems();
        for (int i = 0; i < items.size(); i++) {
            MenuItem item = items.get(i);
            Object value = loadValue(item);
            if (value != null) {
                values.put(item.id(), value);
            }
        }
    }

    private Object loadValue(MenuItem item) {
        String key = KEY_PREFIX + item.id();
        if (item.type() == ItemType.TOGGLE) {
            Object def = item.defaultValue();
            return prefs.getBoolean(key, Boolean.TRUE.equals(def));
        }
        if (item.type() == ItemType.SLIDER) {
            double def = item.defaultValue() instanceof Number ? ((Number) item.defaultValue()).doubleValue() : item.min();
            return MenuStateMachine.clampSlider(item, prefs.getFloat(key, (float) def));
        }
        if (item.type() == ItemType.CHOICE || item.type() == ItemType.DROPDOWN) {
            String def = String.valueOf(item.defaultValue());
            String stored = prefs.getString(key, def);
            return item.option(stored) != null ? stored : def;
        }
        if (item.type() == ItemType.INPUT) {
            String def = item.defaultValue() == null ? "" : String.valueOf(item.defaultValue());
            String stored = prefs.getString(key, def);
            if (stored.length() > item.maxLength()) stored = stored.substring(0, item.maxLength());
            return stored;
        }
        return null;
    }

    private void persistValue(String itemId, Object value) {
        if (value instanceof Boolean) {
            prefs.edit().putBoolean(KEY_PREFIX + itemId, (Boolean) value).apply();
        } else if (value instanceof Number) {
            prefs.edit().putFloat(KEY_PREFIX + itemId, ((Number) value).floatValue()).apply();
        } else if (value instanceof String) {
            prefs.edit().putString(KEY_PREFIX + itemId, (String) value).apply();
        }
    }

    private void persistAll() {
        SharedPreferences.Editor editor = prefs.edit();
        for (Map.Entry<String, Object> entry : values.entrySet()) {
            String key = KEY_PREFIX + entry.getKey();
            Object value = entry.getValue();
            if (value instanceof Boolean) editor.putBoolean(key, (Boolean) value);
            else if (value instanceof Number) editor.putFloat(key, ((Number) value).floatValue());
            else if (value instanceof String) editor.putString(key, (String) value);
        }
        editor.apply();
    }

    private MenuState buildState() {
        MenuState.Builder builder = MenuState.builder(revision);
        for (Map.Entry<String, Object> entry : values.entrySet()) {
            String id = entry.getKey();
            MenuItem item = manifest.findItem(id);
            if (item != null && !isAvailable(item)) {
                // 不可用（未登录账号模式/未放行/停用/规则未满足）时向宿主下发中性值，
                // 避免旧缓存把已开启功能继续带进游戏；用户原选择仍保留在 values 里，解锁后恢复。
                builder.put(id, neutralValue(item), ItemStatus.REVOKED, "");
            } else {
                builder.put(id, entry.getValue(), ItemStatus.APPLIED, "");
            }
        }
        return builder.build();
    }

    private Object neutralValue(MenuItem item) {
        if (item == null) return null;
        if (item.type() == ItemType.TOGGLE) return Boolean.FALSE;
        if (item.type() == ItemType.SLIDER) return item.min();
        if (item.type() == ItemType.CHOICE || item.type() == ItemType.DROPDOWN) return item.defaultValue();
        if (item.type() == ItemType.INPUT) return "";
        return item.defaultValue();
    }

    private void notifyState() {
        MenuState state = buildState();
        List<Listener> copy = new ArrayList<Listener>(listeners);
        for (int i = 0; i < copy.size(); i++) {
            copy.get(i).onStateChanged(state);
        }
    }

    @Override
    public boolean isFeatureAllowed(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return true;
        return nativeMenuGateway.isFeatureAllowed(item.id());
    }

    @Override
    public String featureBlockedReason(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return "";
        return nativeMenuGateway.blockedReasonFor(item.id());
    }

    @Override
    public boolean isGameStopped() {
        return nativeMenuGateway.isGameStopped();
    }

    @Override
    public boolean isAccountLoginMode() {
        return nativeMenuGateway.isAccountLoginMode();
    }

    @Override
    public boolean isFeatureReleased(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return true;
        return nativeMenuGateway.isFeatureAllowed(item.id());
    }

    @Override
    public boolean isFeatureDisabledByPolicy(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return false;
        return nativeMenuGateway.isFeatureDisabledByPolicy(item.id());
    }

    @Override
    public boolean isFeatureVersionBlocked(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return false;
        return nativeMenuGateway.isVersionBlocked(item.id());
    }

    @Override
    public String featureVersionBlockLabel(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return "";
        return nativeMenuGateway.versionBlockLabel();
    }

    @Override
    public FeatureRule featureRule(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return FeatureRule.free();
        FeatureRule rule = nativeMenuGateway.featureRule(item.id());
        return rule == null ? FeatureRule.free() : rule;
    }

    @Override
    public boolean isFeatureRuleSatisfied(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return true;
        FeatureRule rule = featureRule(item);
        if (rule.isFree()) return true;
        if (account == null || !account.loggedIn()) return false;
        AccountAccess access = nativeMenuGateway.currentAccess();
        if (access == null || !access.isValid()) return false;
        return access.isGranted(item.id());
    }

    @Override
    public void unlockFeatureWithPoints(final MenuItem item, final FeatureUnlockCallback callback) {
        if (item == null) {
            if (callback != null) callback.onResult(FeatureUnlockResult.failure(""));
            return;
        }
        nativeMenuGateway.purchasePointsUnlock(item.id(), new RemoteNativeMenuGateway.UnlockCallback() {
            @Override
            public void onResult(final FeatureUnlockResult result) {
                mainHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        if (closed) return;
                        if (result != null && result.ok()) notifyState();
                        if (callback != null) callback.onResult(result);
                    }
                });
            }
        });
    }

    /** 账号登录模式下未登录账号（且游戏未停止）：全部非说明功能项禁止使用；停止游戏优先。 */
    private boolean isLoginRequired() {
        return !nativeMenuGateway.isGameStopped() && nativeMenuGateway.isAccountLoginMode()
                && (account == null || !account.loggedIn());
    }

    /** 打开菜单时刷新一次按版本放行结果（异步，失败保留缓存）。 */
    public void refreshNativeMenuEntitlement() {
        nativeMenuGateway.refreshAsync();
    }

    /** 后台开屏 Toast 回调（主线程）。 */
    public void setStartupToastListener(StartupToastListener listener) {
        startupToastListener = listener;
    }

    @Override
    public boolean areAnnouncementsLoaded() {
        return announcementsLoaded;
    }

    @Override
    public List<Announcement> pendingAnnouncements() {
        List<Announcement> out = new ArrayList<Announcement>();
        for (int i = 0; i < announcements.size(); i++) {
            Announcement a = announcements.get(i);
            if (a == null) continue;
            if (a.onceDevice() && seenAnnouncements.contains(a.id())) continue;
            out.add(a);
        }
        return out;
    }

    @Override
    public void markAnnouncementSeen(Announcement announcement) {
        if (announcement == null || !announcement.onceDevice()) return;
        if (!seenAnnouncements.add(announcement.id())) return;
        persistSeenAnnouncements();
    }

    @Override
    public void setAnnouncementListener(MenuHost.AnnouncementListener listener) {
        announcementListener = listener;
    }

    private void loadSeenAnnouncements() {
        try {
            String raw = GuardCacheStore.readString(context, GUARD_CACHE_ANNOUNCEMENTS_SEEN);
            if (raw == null || raw.isEmpty()) return;
            JSONArray arr = new JSONArray(raw);
            for (int i = 0; i < arr.length(); i++) {
                int id = arr.optInt(i, 0);
                if (id > 0) seenAnnouncements.add(id);
            }
        } catch (Throwable ignored) {
        }
    }

    private void persistSeenAnnouncements() {
        try {
            JSONArray arr = new JSONArray();
            for (Integer id : seenAnnouncements) {
                if (id != null && id > 0) arr.put(id.intValue());
            }
            GuardCacheStore.writeString(context, GUARD_CACHE_ANNOUNCEMENTS_SEEN, arr.toString());
        } catch (Throwable ignored) {
        }
    }

    @Override
    public HostInfo hostInfo() {
        return hostInfo;
    }

    @Override
    public MenuManifest manifest() {
        return manifest;
    }

    @Override
    public MenuState initialState() {
        return buildState();
    }

    @Override
    public AccountSnapshot account() {
        return account;
    }

    @Override
    public AccountGateway accountGateway() {
        return accountGateway;
    }

    @Override
    public void invoke(final MenuAction action, final Callback callback) {
        if (closed) return;
        mainHandler.postDelayed(new Runnable() {
            @Override
            public void run() {
                if (closed) return;
                ActionResult result = execute(action);
                if (callback != null) callback.onResult(result);
            }
        }, 280L);
    }

    private ActionResult execute(MenuAction action) {
        if (action == null) {
            return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_invalid_value));
        }
        MenuItem item = manifest.findItem(action.itemId());
        if (item == null || !item.isInteractive() || !action.actionId().equals(item.actionId())) {
            return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_unknown_action));
        }
        if (!isAvailable(item)) {
            return ActionResult.failure(ErrorCode.UNAVAILABLE, context.getString(R.string.host_unavailable_action));
        }
        String actionId = action.actionId();
        String message;
        boolean dirty = false;

        if ("gameplay.custom.apply".equals(actionId)) {
            String raw = action.value() == null ? "" : String.valueOf(action.value()).trim();
            String targetId = item.inputItemId() == null ? "" : item.inputItemId();
            MenuItem target = manifest.findItem(targetId);
            int maxLength = target == null ? 32 : target.maxLength();
            if (raw.isEmpty()) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_input_empty));
            }
            if (raw.length() > maxLength) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT,
                        context.getString(R.string.host_input_too_long, maxLength));
            }
            values.put(targetId, raw);
            persistValue(targetId, raw);
            message = context.getString(R.string.host_custom_input_applied, raw);
            dirty = true;
        } else {
            return applyValueAction(item, action.value());
        }

        revision++;
        if (dirty) persistAll();
        MenuState state = buildState();
        List<Listener> copy = new ArrayList<Listener>(listeners);
        for (int i = 0; i < copy.size(); i++) {
            copy.get(i).onStateChanged(state);
        }
        return ActionResult.success(state, message);
    }

    private ActionResult applyValueAction(MenuItem item, Object value) {
        String message;
        if (item.type() == ItemType.TOGGLE) {
            if (!(value instanceof Boolean)) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_invalid_value));
            }
            boolean on = (Boolean) value;
            values.put(item.id(), on);
            persistValue(item.id(), on);
            message = context.getString(on ? R.string.host_toggle_on : R.string.host_toggle_off, item.label());
        } else if (item.type() == ItemType.SLIDER) {
            if (!(value instanceof Number)) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_invalid_value));
            }
            double clamped = MenuStateMachine.clampSlider(item, value);
            values.put(item.id(), clamped);
            persistValue(item.id(), clamped);
            message = context.getString(R.string.host_slider_changed, item.label(),
                    MenuStateMachine.formatSlider(item, clamped));
        } else if (item.type() == ItemType.CHOICE || item.type() == ItemType.DROPDOWN) {
            String next = value == null ? "" : String.valueOf(value);
            MenuOption option = item.option(next);
            if (option == null) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_invalid_value));
            }
            values.put(item.id(), next);
            persistValue(item.id(), next);
            message = context.getString(R.string.host_choice_changed, item.label(), option.label());
        } else {
            return ActionResult.failure(ErrorCode.UNAVAILABLE, context.getString(R.string.host_unknown_action));
        }
        revision++;
        persistAll();
        MenuState state = buildState();
        List<Listener> copy = new ArrayList<Listener>(listeners);
        for (int i = 0; i < copy.size(); i++) {
            copy.get(i).onStateChanged(state);
        }
        return ActionResult.success(state, message);
    }

    private boolean isAvailable(MenuItem item) {
        if (item == null) return false;
        if (item.type() == ItemType.NOTE) return true;
        List<String> requires = item.requires();
        for (int i = 0; i < requires.size(); i++) {
            if (!hostInfo.has(requires.get(i))) return false;
        }
        if (isLoginRequired()) return false;
        FeatureRule rule = featureRule(item);
        if (!rule.isFree()) {
            if (account == null || !account.loggedIn()) return false;
            if (!isFeatureRuleSatisfied(item)) return false;
        }
        if (!nativeMenuGateway.isFeatureAllowed(item.id())) return false;
        return true;
    }

    @Override
    public void addListener(Listener listener) {
        if (listener != null && !listeners.contains(listener)) listeners.add(listener);
    }

    @Override
    public void removeListener(Listener listener) {
        listeners.remove(listener);
    }

    @Override
    public void close() {
        closed = true;
        listeners.clear();
        announcementListener = null;
        mainHandler.removeCallbacksAndMessages(null);
        accountGateway.shutdown();
        nativeMenuGateway.shutdown();
    }
}
