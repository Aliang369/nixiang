package com.starry.menu.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;

import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.Announcement;
import com.starry.menu.model.ErrorCode;
import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.FeatureUnlockResult;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.ItemSnapshot;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuOption;
import com.starry.menu.model.MenuState;

import java.lang.reflect.Method;
import java.util.List;

/** 包装模板 LocalMenuHost，把当前已放行且可用的有效状态同步给圣翼传说 native 桥。 */
public final class Sycs1MenuHost implements MenuHost {
    private static final String TAG = "Sycs1MenuHost";
    private static final String HOOKS = "com.starry.magic.sycs1.Sycs1Hooks";
    private static final String PREFS = "sycs1_host";
    private static final String KEY_ROULETTE = "roulette_sel";
    private final LocalMenuHost inner;
    private final SharedPreferences prefs;
    private int rouletteSel = -1;
    private boolean closed;

    private final MenuHost.Listener syncListener = new MenuHost.Listener() {
        @Override
        public void onStateChanged(MenuState state) {
            syncState(state);
        }

        @Override
        public void onAccountChanged(AccountSnapshot snapshot) {
            syncState(inner.initialState());
        }
    };

    public Sycs1MenuHost(LocalMenuHost inner, Context context) {
        this.inner = inner;
        this.prefs = context.getApplicationContext().getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        this.rouletteSel = prefs.getInt(KEY_ROULETTE, -1);
        inner.addListener(syncListener);
        syncState(inner.initialState());
    }

    private static boolean boolValue(MenuState state, String id, boolean fallback) {
        if (state == null) return fallback;
        ItemSnapshot snap = state.item(id);
        if (snap == null || snap.value() == null) return fallback;
        Object v = snap.value();
        if (v instanceof Boolean) return ((Boolean) v).booleanValue();
        return Boolean.parseBoolean(String.valueOf(v));
    }

    private static int intValue(MenuState state, String id, int fallback) {
        if (state == null) return fallback;
        ItemSnapshot snap = state.item(id);
        if (snap == null || snap.value() == null) return fallback;
        try {
            Object raw = snap.value();
            return raw instanceof Number ? ((Number) raw).intValue() : Integer.parseInt(String.valueOf(raw).trim());
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    private static int clamp(int value, int min, int max) {
        return value < min ? min : (value > max ? max : value);
    }

    /** 任何宿主侧门控（账号模式未登录/功能未放行/停用/规则未满足）都按不可用处理。 */
    private boolean isEffectivelyAvailable(String id) {
        MenuItem item = inner.manifest().findItem(id);
        if (item == null) return false;
        if (inner.isGameStopped()) return false;
        if (inner.isFeatureDisabledByPolicy(item)) return false;
        if (inner.isFeatureVersionBlocked(item)) return false;
        AccountSnapshot acc = inner.account();
        boolean loggedIn = acc != null && acc.loggedIn();
        if (inner.isAccountLoginMode() && !loggedIn) return false;
        FeatureRule rule = inner.featureRule(item);
        if (!rule.isFree()) {
            if (!loggedIn) return false;
            if (!inner.isFeatureRuleSatisfied(item)) return false;
        }
        return inner.isFeatureAllowed(item);
    }

    private void syncState(MenuState state) {
        if (closed) return;
        if (state == null) state = inner.initialState();
        boolean damageAllowed = isEffectivelyAvailable("combat.damageRate");
        int damage = damageAllowed ? clamp(intValue(state, "combat.damageRate", 100), 1, 1000) : 1;
        boolean invincible = isEffectivelyAvailable("combat.invincible")
                && boolValue(state, "combat.invincible", false);
        boolean aoe = isEffectivelyAvailable("combat.aoe")
                && boolValue(state, "combat.aoe", false);
        boolean gem = isEffectivelyAvailable("gem.synthesis")
                && boolValue(state, "gem.synthesis", false);
        boolean socket3 = isEffectivelyAvailable("equip.socket3")
                && boolValue(state, "equip.socket3", false);
        boolean mapOn = isEffectivelyAvailable("map.teleport")
                && boolValue(state, "map.teleport", false);
        boolean fishAuto = isEffectivelyAvailable("fish.auto")
                && boolValue(state, "fish.auto", false);
        boolean fishRare = isEffectivelyAvailable("fish.rare")
                && boolValue(state, "fish.rare", false);
        boolean rouletteAllowed = isEffectivelyAvailable("roulette.reward")
                && isEffectivelyAvailable("roulette.apply");
        int rSel = rouletteAllowed ? rouletteSel : -1;
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method apply = cls.getMethod("applyState", int.class, int.class, int.class,
                    int.class, int.class, int.class, int.class, int.class, int.class);
            apply.invoke(null, damage, invincible ? 1 : 0, aoe ? 1 : 0, gem ? 1 : 0,
                    socket3 ? 1 : 0, mapOn ? 1 : 0, rSel, fishAuto ? 1 : 0, fishRare ? 1 : 0);
        } catch (Throwable t) {
            Log.w(TAG, "sync native state failed: " + t);
        }
    }

    @Override
    public void invoke(final MenuAction action, final Callback callback) {
        if (closed) {
            if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.UNAVAILABLE, ""));
            return;
        }
        String aid = action == null ? "" : action.actionId();
        if ("gameplay.roulette.apply".equals(aid)) {
            handleRouletteApply(action, callback);
            return;
        }
        inner.invoke(action, new Callback() {
            @Override
            public void onResult(ActionResult result) {
                if (result != null && result.ok()) syncState(result.state());
                if (callback != null) callback.onResult(result);
            }
        });
    }

    private void handleRouletteApply(MenuAction action, Callback callback) {
        MenuItem actionItem = inner.manifest().findItem(action.itemId());
        MenuItem rewardItem = inner.manifest().findItem("roulette.reward");
        if (actionItem == null || rewardItem == null
                || !action.actionId().equals(actionItem.actionId())) {
            if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, ""));
            return;
        }
        if (!isEffectivelyAvailable(actionItem.id()) || !isEffectivelyAvailable(rewardItem.id())) {
            if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.UNAVAILABLE, ""));
            return;
        }
        String raw = action.value() == null ? "" : String.valueOf(action.value()).trim();
        MenuOption option = rewardItem.option(raw);
        int code = -1;
        try { code = Integer.parseInt(raw); } catch (Throwable ignored) { }
        if (option == null || code < 0 || code > 31) {
            if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, ""));
            return;
        }
        rouletteSel = code;
        prefs.edit().putInt(KEY_ROULETTE, rouletteSel).apply();
        syncState(inner.initialState());
        Log.i(TAG, "roulette reward set code=" + rouletteSel + " label=" + option.label());
        if (callback != null) callback.onResult(ActionResult.success(null, "转盘奖励已设为：" + option.label()));
    }

    @Override public HostInfo hostInfo() { return inner.hostInfo(); }
    @Override public MenuManifest manifest() { return inner.manifest(); }
    @Override public MenuState initialState() { return inner.initialState(); }
    @Override public AccountSnapshot account() { return inner.account(); }
    @Override public AccountGateway accountGateway() { return inner.accountGateway(); }
    @Override public boolean isFeatureAllowed(MenuItem item) { return inner.isFeatureAllowed(item); }
    @Override public boolean isFeatureReleased(MenuItem item) { return inner.isFeatureReleased(item); }
    @Override public boolean isFeatureDisabledByPolicy(MenuItem item) { return inner.isFeatureDisabledByPolicy(item); }
    @Override public boolean isFeatureVersionBlocked(MenuItem item) { return inner.isFeatureVersionBlocked(item); }
    @Override public String featureVersionBlockLabel(MenuItem item) { return inner.featureVersionBlockLabel(item); }
    @Override public FeatureRule featureRule(MenuItem item) { return inner.featureRule(item); }
    @Override public boolean isFeatureRuleSatisfied(MenuItem item) { return inner.isFeatureRuleSatisfied(item); }
    @Override public String featureBlockedReason(MenuItem item) { return inner.featureBlockedReason(item); }
    @Override public boolean isGameStopped() { return inner.isGameStopped(); }
    @Override public boolean isAccountLoginMode() { return inner.isAccountLoginMode(); }
    @Override public boolean areAnnouncementsLoaded() { return inner.areAnnouncementsLoaded(); }
    @Override public List<Announcement> pendingAnnouncements() { return inner.pendingAnnouncements(); }
    @Override public void markAnnouncementSeen(Announcement a) { inner.markAnnouncementSeen(a); }
    @Override public void setAnnouncementListener(AnnouncementListener l) { inner.setAnnouncementListener(l); }

    @Override
    public void unlockFeatureWithPoints(MenuItem item, FeatureUnlockCallback callback) {
        inner.unlockFeatureWithPoints(item, callback);
    }

    @Override public void addListener(Listener listener) { inner.addListener(listener); }
    @Override public void removeListener(Listener listener) { inner.removeListener(listener); }

    @Override
    public void close() {
        if (closed) return;
        closed = true;
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method clear = cls.getMethod("clearAll");
            clear.invoke(null);
        } catch (Throwable t) {
            Log.w(TAG, "clear native state failed: " + t);
        }
        inner.removeListener(syncListener);
        inner.close();
    }
}
