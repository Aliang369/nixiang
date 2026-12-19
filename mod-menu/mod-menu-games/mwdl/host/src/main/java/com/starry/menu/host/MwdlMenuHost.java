package com.starry.menu.host;

import android.util.Log;

import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.Announcement;
import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.FeatureUnlockResult;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.ItemSnapshot;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuState;

import java.lang.reflect.Method;
import java.util.List;

/** 包装模板 LocalMenuHost，只把当前已放行且可用的七项有效状态同步给 mwdl native 桥。 */
public final class MwdlMenuHost implements MenuHost {
    private static final String TAG = "MwdlMenuHost";
    private static final String HOOKS = "com.starry.magic.mwdl.MwdlHooks";
    private final LocalMenuHost inner;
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

    public MwdlMenuHost(LocalMenuHost inner) {
        this.inner = inner;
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
        boolean speedAllowed = isEffectivelyAvailable("combat.moveSpeed");
        int speed = speedAllowed ? clamp(intValue(state, "combat.moveSpeed", 1), 1, 10) : 1;
        boolean infinite = isEffectivelyAvailable("combat.infiniteSkill")
                && boolValue(state, "combat.infiniteSkill", false);
        boolean autoFight = isEffectivelyAvailable("combat.autoFight")
                && boolValue(state, "combat.autoFight", false);
        boolean pickAll = isEffectivelyAvailable("combat.pickAll")
                && boolValue(state, "combat.pickAll", false);
        boolean kill = isEffectivelyAvailable("combat.kill")
                && boolValue(state, "combat.kill", false);
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method apply = cls.getMethod("applyState", int.class, int.class, int.class,
                    int.class, int.class, int.class, int.class);
            apply.invoke(null, damage, invincible ? 1 : 0, speed, infinite ? 1 : 0,
                    autoFight ? 1 : 0, pickAll ? 1 : 0, kill ? 1 : 0);
            Log.i(TAG, "apply damage=" + damage + " inv=" + invincible + " speed=" + speed
                    + " uls=" + infinite + " af=" + autoFight + " pick=" + pickAll + " kill=" + kill);
        } catch (Throwable t) {
            Log.w(TAG, "sync native state failed: " + t);
        }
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

    @Override
    public void invoke(MenuAction action, final Callback callback) {
        inner.invoke(action, new Callback() {
            @Override
            public void onResult(ActionResult result) {
                if (result != null && result.ok()) syncState(result.state());
                if (callback != null) callback.onResult(result);
            }
        });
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
