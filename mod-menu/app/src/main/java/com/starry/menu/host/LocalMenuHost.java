package com.starry.menu.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.Capabilities;
import com.starry.menu.model.ConnectionState;
import com.starry.menu.model.ErrorCode;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.ItemSnapshot;
import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuOption;
import com.starry.menu.model.MenuPreferenceKeys;
import com.starry.menu.model.MenuState;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** Local host that persists configuration and UI preferences; reports the game link honestly. */
public final class LocalMenuHost implements MenuHost {
    private static final String PREFS_NAME = "starlight_menu_state";
    private static final String KEY_PREFIX = "v:";

    private final Context context;
    private final MenuManifest manifest;
    private final SharedPreferences prefs;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final List<Listener> listeners = new ArrayList<Listener>();
    private final Map<String, Object> values = new LinkedHashMap<String, Object>();
    private final HostInfo hostInfo;
    private final AccountSnapshot account;
    private long revision = 1L;
    private boolean closed;

    public LocalMenuHost(Context context) {
        this.context = context.getApplicationContext();
        this.manifest = StarlightCatalog.build(this.context);
        this.prefs = this.context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        this.hostInfo = new HostInfo("local", Arrays.asList(
                Capabilities.STATE_READ,
                Capabilities.STATE_EVENTS,
                Capabilities.ACTION_INVOKE,
                Capabilities.SETTINGS_PERSIST));
        this.account = new AccountSnapshot(
                false,
                this.context.getString(R.string.account_nickname_logged_out),
                "—",
                this.context.getString(R.string.account_membership_none),
                this.context.getString(R.string.account_benefits_none),
                "—",
                false,
                this.context.getString(R.string.account_device_none),
                this.context.getString(R.string.account_connection_disconnected),
                ConnectionState.DISCONNECTED);
        loadValues();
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
        if (item.type() == ItemType.CHOICE) {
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
            builder.put(entry.getKey(), entry.getValue(), ItemStatus.APPLIED, "");
        }
        return builder.build();
    }

    private void notifyState() {
        MenuState state = buildState();
        List<Listener> copy = new ArrayList<Listener>(listeners);
        for (int i = 0; i < copy.size(); i++) {
            copy.get(i).onStateChanged(state);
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

        if ("gameplay.quick.applyRecommended".equals(actionId)) {
            applyRecommended();
            message = context.getString(R.string.host_recommended_applied);
            dirty = true;
        } else if ("gameplay.quick.turnOffAll".equals(actionId)) {
            turnOffAll();
            message = context.getString(R.string.host_turn_off_applied);
            dirty = true;
        } else if ("prefs.applyProfileName".equals(actionId)) {
            String raw = action.value() == null ? "" : String.valueOf(action.value()).trim();
            if (raw.isEmpty()) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_profile_empty));
            }
            if (raw.length() > item.maxLength()) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_profile_too_long));
            }
            String targetId = item.inputItemId() == null ? MenuPreferenceKeys.PROFILE_NAME : item.inputItemId();
            values.put(targetId, raw);
            persistValue(targetId, raw);
            message = context.getString(R.string.host_profile_applied, raw);
            dirty = true;
        } else if ("gameplay.custom.apply".equals(actionId)) {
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
        } else if ("prefs.resetAll".equals(actionId)) {
            resetToDefaults();
            message = context.getString(R.string.host_reset_done);
            dirty = true;
        } else if ("account.bindDevice".equals(actionId) || "account.unbindDevice".equals(actionId)
                || "account.logout".equals(actionId)) {
            return ActionResult.failure(ErrorCode.UNAVAILABLE, context.getString(R.string.host_not_logged_in));
        } else if ("prefs.glass".equals(actionId)) {
            String next = action.value() == null ? "" : String.valueOf(action.value());
            MenuOption option = item.option(next);
            if (option == null) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_invalid_value));
            }
            values.put(item.id(), next);
            persistValue(item.id(), next);
            message = context.getString(R.string.host_glass_changed, option.label());
            dirty = true;
        } else if ("prefs.reduceMotion".equals(actionId)) {
            if (!(action.value() instanceof Boolean)) {
                return ActionResult.failure(ErrorCode.INVALID_ARGUMENT, context.getString(R.string.host_invalid_value));
            }
            boolean on = (Boolean) action.value();
            values.put(item.id(), on);
            persistValue(item.id(), on);
            message = context.getString(on ? R.string.host_toggle_on : R.string.host_toggle_off, item.label());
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
        } else if (item.type() == ItemType.CHOICE) {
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
        List<String> requires = item.requires();
        for (int i = 0; i < requires.size(); i++) {
            if (!hostInfo.has(requires.get(i))) return false;
        }
        return true;
    }

    private void applyRecommended() {
        for (int i = 0; i < manifest.allItems().size(); i++) {
            MenuItem item = manifest.allItems().get(i);
            if ("combat.oneHit".equals(item.id())) values.put(item.id(), Boolean.TRUE);
            else if ("combat.godMode".equals(item.id())) values.put(item.id(), Boolean.TRUE);
            else if ("combat.freezeTimer".equals(item.id())) values.put(item.id(), Boolean.FALSE);
            else if ("combat.damage".equals(item.id())) values.put(item.id(), 25d);
            else if ("resources.infiniteCoins".equals(item.id())) values.put(item.id(), Boolean.TRUE);
            else if ("resources.autoCollect".equals(item.id())) values.put(item.id(), Boolean.TRUE);
        }
    }

    private void turnOffAll() {
        for (int t = 0; t < manifest.tabs().size(); t++) {
            MenuTab tab = manifest.tabs().get(t);
            if (!MenuTabIds.GAMEPLAY.equals(tab.id())) continue;
            for (int s = 0; s < tab.sections().size(); s++) {
                List<MenuItem> items = tab.sections().get(s).items();
                for (int i = 0; i < items.size(); i++) {
                    MenuItem item = items.get(i);
                    if (item.type() == ItemType.TOGGLE) values.put(item.id(), Boolean.FALSE);
                    else if (item.type() == ItemType.SLIDER) values.put(item.id(), item.min());
                    else if (item.type() == ItemType.CHOICE) values.put(item.id(), item.defaultValue());
                }
            }
        }
    }

    private void resetToDefaults() {
        values.clear();
        prefs.edit().clear().apply();
        List<MenuItem> items = manifest.allItems();
        for (int i = 0; i < items.size(); i++) {
            MenuItem item = items.get(i);
            if (item.type() == ItemType.TOGGLE || item.type() == ItemType.SLIDER
                    || item.type() == ItemType.CHOICE || item.type() == ItemType.INPUT) {
                values.put(item.id(), item.defaultValue());
            }
        }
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
        mainHandler.removeCallbacksAndMessages(null);
    }
}
