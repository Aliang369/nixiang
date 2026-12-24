package com.starry.menu.host;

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
import com.starry.menu.model.MenuState;

import java.lang.reflect.Method;
import java.util.List;

/** 包装模板 LocalMenuHost，把经过门控的 12 项状态同步到霓虹深渊2私有 native 桥。 */
public final class Nhsy2MenuHost implements MenuHost {
    private static final String TAG = "Nhsy2MenuHost";
    private static final String HOOKS = "com.starry.magic.nhsy2.Nhsy2Hooks";
    private final LocalMenuHost inner;
    private boolean closed;

    private final MenuHost.Listener syncListener = new MenuHost.Listener() {
        @Override public void onStateChanged(MenuState state) { syncState(state); }
        @Override public void onAccountChanged(AccountSnapshot snapshot) { syncState(inner.initialState()); }
    };

    public Nhsy2MenuHost(LocalMenuHost inner) {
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

    private static int intValue(MenuState state, String id, int fallback, int min, int max) {
        if (state == null) return fallback;
        ItemSnapshot snap = state.item(id);
        if (snap == null || snap.value() == null) return fallback;
        int v = fallback;
        try {
            Object raw = snap.value();
            v = raw instanceof Number ? ((Number) raw).intValue() : Integer.parseInt(String.valueOf(raw));
        } catch (Throwable ignored) { }
        return Math.max(min, Math.min(max, v));
    }

    /** 账号模式、功能未放行、版本停用或规则未满足时都按关闭处理。 */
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

    private int toggle(MenuState state, String id) {
        return isEffectivelyAvailable(id) && boolValue(state, id, false) ? 1 : 0;
    }

    private void syncState(MenuState state) {
        if (closed) return;
        if (state == null) state = inner.initialState();
        int dmg = isEffectivelyAvailable("combat.damageMultiplier")
                ? intValue(state, "combat.damageMultiplier", 1, 1, 100) : 1;
        int spd = isEffectivelyAvailable("movement.speedMultiplier")
                ? intValue(state, "movement.speedMultiplier", 1, 1, 10) : 1;
        int inv = toggle(state, "combat.invincible");
        int full = toggle(state, "combat.fullscreenAttack");
        int jump = toggle(state, "movement.infiniteJump");
        int std = toggle(state, "unlock.standardEdition");
        int bomb = toggle(state, "economy.infiniteBombs");
        int coin = toggle(state, "economy.infiniteCoins");
        int crystal = toggle(state, "economy.infiniteCrystals");
        int key = toggle(state, "economy.infiniteKeys");
        int rainbow = toggle(state, "economy.infiniteRainbowKeys");
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method apply = cls.getMethod("applyState", int.class, int.class, int.class, int.class,
                    int.class, int.class, int.class, int.class, int.class, int.class, int.class);
            apply.invoke(null, dmg, spd, inv, full, jump, std, bomb, coin, crystal, key, rainbow);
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
        if (closed) return;
        if (action != null && "weapon.upgrade".equals(action.itemId())) {
            if (!isEffectivelyAvailable(action.itemId())) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.UNAVAILABLE, "当前不可用"));
                return;
            }
            try {
                Class<?> cls = Class.forName(HOOKS);
                cls.getMethod("upgrade").invoke(null);
                if (callback != null) callback.onResult(ActionResult.success(null, "已请求武器升级"));
            } catch (Throwable t) {
                Log.w(TAG, "weapon upgrade failed: " + t);
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INTERNAL, "武器升级失败"));
            }
            return;
        }
        inner.invoke(action, new Callback() {
            @Override public void onResult(ActionResult result) {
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
            cls.getMethod("clearAll").invoke(null);
        } catch (Throwable t) {
            Log.w(TAG, "clear native state failed: " + t);
        }
        inner.removeListener(syncListener);
        inner.close();
    }
}
