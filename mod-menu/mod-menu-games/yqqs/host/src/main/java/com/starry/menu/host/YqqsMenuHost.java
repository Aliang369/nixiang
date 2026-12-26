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

/** 包装模板 LocalMenuHost，把六项菜单状态同步给 yqqs 私有 native 桥。 */
public final class YqqsMenuHost implements MenuHost {
    private static final String TAG = "YqqsMenuHost";
    private static final String HOOKS = "com.starry.magic.yqqs.YqqsHooks";
    private static final String ID_RES = "resource.infinite";
    private static final String ID_DMG = "combat.damageMultiplier";
    private static final String ID_INV = "combat.invincible";
    private static final String ID_SKILL = "skill.infinite";
    private static final String ID_MSPEED = "movement.speedMultiplier";
    private static final String ID_FSPEED = "combat.fireRateMultiplier";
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

    public YqqsMenuHost(LocalMenuHost inner) {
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
        } catch (Throwable ignored) {
        }
        return Math.max(min, Math.min(max, v));
    }

    private static boolean nativeAvailable(MenuItem item) {
        if (item == null) return true;
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method m = cls.getMethod("isAvailable", String.class);
            Object r = m.invoke(null, item.id());
            return !(r instanceof Boolean) || ((Boolean) r).booleanValue();
        } catch (Throwable t) {
            return true;
        }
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
        return inner.isFeatureAllowed(item) && nativeAvailable(item);
    }

    private void syncState(MenuState state) {
        if (closed) return;
        if (state == null) state = inner.initialState();
        int res = (isEffectivelyAvailable(ID_RES) && boolValue(state, ID_RES, false)) ? 1 : 0;
        int dmg = isEffectivelyAvailable(ID_DMG) ? intValue(state, ID_DMG, 1, 1, 100) : 1;
        int inv = (isEffectivelyAvailable(ID_INV) && boolValue(state, ID_INV, false)) ? 1 : 0;
        int skill = (isEffectivelyAvailable(ID_SKILL) && boolValue(state, ID_SKILL, false)) ? 1 : 0;
        int mspeed = isEffectivelyAvailable(ID_MSPEED) ? intValue(state, ID_MSPEED, 1, 1, 3) : 1;
        int fspeed = isEffectivelyAvailable(ID_FSPEED) ? intValue(state, ID_FSPEED, 1, 1, 10) : 1;
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method apply = cls.getMethod("applyState", int.class, int.class, int.class, int.class, int.class, int.class);
            apply.invoke(null, res, dmg, inv, skill, mspeed, fspeed);
        } catch (Throwable t) {
            Log.w(TAG, "sync native state failed: " + t);
        }
    }

    @Override public HostInfo hostInfo() { return inner.hostInfo(); }
    @Override public MenuManifest manifest() { return inner.manifest(); }
    @Override public MenuState initialState() { return inner.initialState(); }
    @Override public AccountSnapshot account() { return inner.account(); }
    @Override public AccountGateway accountGateway() { return inner.accountGateway(); }

    @Override
    public boolean isFeatureAllowed(MenuItem item) {
        if (!inner.isFeatureAllowed(item)) return false;
        return item == null || nativeAvailable(item);
    }

    @Override public boolean isFeatureReleased(MenuItem item) { return inner.isFeatureReleased(item); }
    @Override public boolean isFeatureDisabledByPolicy(MenuItem item) { return inner.isFeatureDisabledByPolicy(item); }
    @Override public boolean isFeatureVersionBlocked(MenuItem item) { return inner.isFeatureVersionBlocked(item); }
    @Override public String featureVersionBlockLabel(MenuItem item) { return inner.featureVersionBlockLabel(item); }
    @Override public FeatureRule featureRule(MenuItem item) { return inner.featureRule(item); }
    @Override public boolean isFeatureRuleSatisfied(MenuItem item) { return inner.isFeatureRuleSatisfied(item); }

    @Override
    public String featureBlockedReason(MenuItem item) {
        String r = inner.featureBlockedReason(item);
        if ((r == null || r.isEmpty()) && item != null && !nativeAvailable(item)) return "当前版本未适配";
        return r;
    }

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
