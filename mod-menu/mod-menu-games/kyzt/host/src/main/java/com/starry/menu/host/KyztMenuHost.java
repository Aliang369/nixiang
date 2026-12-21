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

/** 包装模板 LocalMenuHost，把经过门控的 7 项状态同步到旷野征途私有 native 桥；+9999 三个动作按钮由本类直发。 */
public final class KyztMenuHost implements MenuHost {
    private static final String TAG = "KyztMenuHost";
    private static final String HOOKS = "com.starry.magic.kyzt.KyztHooks";
    private final LocalMenuHost inner;
    private boolean closed;

    private final MenuHost.Listener syncListener = new MenuHost.Listener() {
        @Override public void onStateChanged(MenuState state) { syncState(state); }
        @Override public void onAccountChanged(AccountSnapshot snapshot) { syncState(inner.initialState()); }
    };

    public KyztMenuHost(LocalMenuHost inner) {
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
        int speed = toggle(state, "gameplay.speed");
        int inv = toggle(state, "combat.invincible");
        int dmg100 = toggle(state, "combat.damage100");
        int noAd = toggle(state, "ads.noAds");
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method apply = cls.getMethod("applyState", int.class, int.class, int.class, int.class);
            apply.invoke(null, speed, inv, dmg100, noAd);
        } catch (Throwable t) {
            Log.w(TAG, "sync native state failed: " + t);
        }
    }

    private static int grantKind(String itemId) {
        if ("economy.gold9999".equals(itemId)) return 1;
        if ("economy.diamond9999".equals(itemId)) return 2;
        if ("economy.point9999".equals(itemId)) return 3;
        return 0;
    }

    private static String grantMessage(int kind) {
        if (kind == 1) return "金币 +9999 已发放";
        if (kind == 2) return "钻石 +9999 已发放";
        return "积分 +9999 已发放";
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
        final int kind = action == null ? 0 : grantKind(action.itemId());
        if (kind > 0) {
            if (!isEffectivelyAvailable(action.itemId())) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.UNAVAILABLE, "当前不可用"));
                return;
            }
            try {
                Class<?> cls = Class.forName(HOOKS);
                Method grant = cls.getMethod("grant", int.class);
                grant.invoke(null, kind);
                if (callback != null) callback.onResult(ActionResult.success(null, grantMessage(kind)));
            } catch (Throwable t) {
                Log.w(TAG, "grant failed: " + t);
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INTERNAL, "发放失败"));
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
