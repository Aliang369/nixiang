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

/** 包装模板 LocalMenuHost，把两项菜单状态同步给 gzlj 私有 native 桥。 */
public final class GzljMenuHost implements MenuHost {
    private static final String TAG = "GzljMenuHost";
    private static final String HOOKS = "com.starry.magic.gzlj.GzljHooks";
    private static final String ID_ATTR = "gameplay.attrValue";
    private static final String ID_ATTR_APPLY = "gameplay.attrValue.apply";
    private static final String ID_SPEED = "gameplay.globalSpeed";
    private static final int ATTR_MIN = 1;
    private static final int ATTR_MAX = 999999;
    private static final long ATTR_MAX_LONG = 9999999999L;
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

    public GzljMenuHost(LocalMenuHost inner) {
        this.inner = inner;
        inner.addListener(syncListener);
        syncState(inner.initialState());
    }

    private static String stringValue(MenuState state, String id, String fallback) {
        if (state == null) return fallback;
        ItemSnapshot snap = state.item(id);
        if (snap == null || snap.value() == null) return fallback;
        return String.valueOf(snap.value());
    }

    private static int intValue(MenuState state, String id, int fallback, int min, int max) {
        if (state == null) return fallback;
        ItemSnapshot snap = state.item(id);
        if (snap == null || snap.value() == null) return fallback;
        int v = fallback;
        try {
            Object raw = snap.value();
            v = raw instanceof Number ? ((Number) raw).intValue() : Integer.parseInt(String.valueOf(raw).trim());
        } catch (Throwable ignored) {
        }
        return Math.max(min, Math.min(max, v));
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
        long attrVal = 9999L;
        if (isEffectivelyAvailable(ID_ATTR)) {
            String raw = stringValue(state, ID_ATTR, "9999").trim();
            try {
                attrVal = Math.max(ATTR_MIN, Math.min(ATTR_MAX_LONG, Long.parseLong(raw)));
            } catch (Throwable ignored) {
                attrVal = 9999L;
            }
        }
        int speed = isEffectivelyAvailable(ID_SPEED) ? intValue(state, ID_SPEED, 1, 1, 10) : 1;
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method apply = cls.getMethod("applyState", long.class, int.class);
            apply.invoke(null, attrVal, speed);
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
        if (closed) {
            if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.UNAVAILABLE, ""));
            return;
        }
        String aid = action == null ? "" : action.actionId();
        if ("gameplay.custom.apply".equals(aid)) {
            if (!isEffectivelyAvailable(ID_ATTR_APPLY)) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.UNAVAILABLE, "该功能当前不可用"));
                return;
            }
            String raw = action.value() == null ? "" : String.valueOf(action.value()).trim();
            if (!raw.matches("\\d{1,10}")) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, "属性数值需为 1-9999999999 的整数"));
                return;
            }
            long lv;
            try { lv = Long.parseLong(raw); } catch (Throwable ex) { lv = -1; }
            if (lv < ATTR_MIN || lv > ATTR_MAX_LONG) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, "属性数值需为 1-9999999999 的整数"));
                return;
            }
            final String normalized = String.valueOf(lv);
            inner.invoke(new MenuAction(action.actionId(), action.itemId(), normalized), new Callback() {
                @Override public void onResult(ActionResult result) {
                    if (result != null && result.ok()) syncState(result.state());
                    if (callback != null) callback.onResult(result);
                }
            });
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
            Method clear = cls.getMethod("clearAll");
            clear.invoke(null);
        } catch (Throwable t) {
            Log.w(TAG, "clear native state failed: " + t);
        }
        inner.removeListener(syncListener);
        inner.close();
    }
}
