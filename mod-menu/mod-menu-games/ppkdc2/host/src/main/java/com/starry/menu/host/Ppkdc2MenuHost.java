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
import com.starry.menu.model.MenuState;

import java.lang.reflect.Method;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CopyOnWriteArrayList;

/** 包装模板 LocalMenuHost：校验两个车速输入、仲裁默认/快捷档位并同步 native。 */
public final class Ppkdc2MenuHost implements MenuHost {
    private static final String TAG = "Ppkdc2MenuHost";
    private static final String HOOKS = "com.starry.magic.ppkdc2.Ppkdc2Hooks";
    private static final String PREFS = "ppkdc2_shortcuts";
    private static final int MIN = 100;
    private static final int MAX = 200;
    /** 氮气延长输入上限：5.00 秒，以百分之一秒存储（0..500）。 */
    private static final int EXTEND_MAX = 500;
    private final LocalMenuHost inner;
    private final SharedPreferences prefs;
    private boolean closed;
    /** 当前生效快捷：0=无（用游戏功能默认配置），1..3=快捷编号。不持久化，进程重启默认关闭。 */
    private int active = 0;
    private boolean shortcutsEnabled = false;
    private final boolean[] shown = new boolean[4];
    private final int[] normal = new int[4];
    private final int[] nitro = new int[4];
    private final int[] extend = new int[4];
    private final CopyOnWriteArrayList<Runnable> shortcutListeners = new CopyOnWriteArrayList<Runnable>();

    private final MenuHost.Listener syncListener = new MenuHost.Listener() {
        @Override public void onStateChanged(MenuState state) { syncState(state); }
        @Override public void onAccountChanged(AccountSnapshot snapshot) { syncState(inner.initialState()); }
    };

    public Ppkdc2MenuHost(LocalMenuHost inner, Context context) {
        this.inner = inner;
        this.prefs = context.getApplicationContext().getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        for (int i = 1; i <= 3; i++) {
            shown[i] = prefs.getBoolean("show_" + i, false);
            normal[i] = clamp(prefs.getInt("normal_" + i, 100));
            nitro[i] = clamp(prefs.getInt("nitro_" + i, 100));
            extend[i] = clampExtend(prefs.getInt("extend_" + i, 0));
        }
        inner.addListener(syncListener);
        syncState(inner.initialState());
    }

    public static int clamp(int v) { return v < MIN ? MIN : (v > MAX ? MAX : v); }

    /** 解析 1.00–2.00（最多两位小数）为百分之一倍率；非法返回 -1。 */
    public static int parseHundredths(String raw) {
        if (raw == null) return -1;
        String s = raw.trim();
        if (!s.matches("^[12](\\.[0-9]{1,2})?$")) return -1;
        try {
            double d = Double.parseDouble(s);
            if (Double.isNaN(d) || d < 1.0d || d > 2.0d) return -1;
            return (int) Math.round(d * 100.0d);
        } catch (Throwable ignored) { return -1; }
    }

    public static String formatHundredths(int hundredths) {
        return String.format(Locale.US, "%.2f", clamp(hundredths) / 100.0d);
    }

    public static int clampExtend(int v) { return v < 0 ? 0 : (v > EXTEND_MAX ? EXTEND_MAX : v); }

    /** 解析 0.00–5.00（最多两位小数）为百分之一秒；非法返回 -1。 */
    public static int parseExtendHundredths(String raw) {
        if (raw == null) return -1;
        String s = raw.trim();
        if (!s.matches("^[0-5](\\.[0-9]{1,2})?$")) return -1;
        try {
            double d = Double.parseDouble(s);
            if (Double.isNaN(d) || d < 0.0d || d > 5.0d) return -1;
            return (int) Math.round(d * 100.0d);
        } catch (Throwable ignored) { return -1; }
    }

    public static String formatExtendHundredths(int hundredths) {
        return String.format(Locale.US, "%.2f", clampExtend(hundredths) / 100.0d);
    }

    private static String stringValue(MenuState state, String id) {
        if (state == null) return "";
        ItemSnapshot snap = state.item(id);
        if (snap == null || snap.value() == null) return "";
        return String.valueOf(snap.value());
    }

    private static boolean boolValue(MenuState state, String id, boolean fallback) {
        if (state == null) return fallback;
        ItemSnapshot snap = state.item(id);
        if (snap == null || snap.value() == null) return fallback;
        Object v = snap.value();
        if (v instanceof Boolean) return ((Boolean) v).booleanValue();
        return Boolean.parseBoolean(String.valueOf(v));
    }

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

    /** 后台放行且账号/规则允许；用于区分“未放行”和“开关未开”。 */
    public boolean isShortcutFeatureAllowed() {
        return !closed && isEffectivelyAvailable("workshop.shortcuts");
    }

    /** 游戏功能里的「快捷悬浮球」总开关已打开且允许使用。 */
    public boolean isShortcutFeatureAvailable() {
        return !closed && shortcutsEnabled;
    }

    public int activeShortcut() { return active; }
    public boolean isShortcutShown(int idx) { return idx >= 1 && idx <= 3 && shown[idx]; }
    public int shortcutNormal(int idx) { return idx >= 1 && idx <= 3 ? normal[idx] : 100; }
    public int shortcutNitro(int idx) { return idx >= 1 && idx <= 3 ? nitro[idx] : 100; }
    public int shortcutExtend(int idx) { return idx >= 1 && idx <= 3 ? extend[idx] : 0; }

    public void addShortcutListener(Runnable listener) {
        if (listener != null && !shortcutListeners.contains(listener)) shortcutListeners.add(listener);
    }

    public void removeShortcutListener(Runnable listener) {
        if (listener != null) shortcutListeners.remove(listener);
    }

    private void notifyShortcutListeners() {
        for (Runnable r : shortcutListeners) {
            try { r.run(); } catch (Throwable t) { Log.w(TAG, "shortcut listener failed: " + t); }
        }
    }

    public void setShortcutShown(int idx, boolean value) {
        if (closed || idx < 1 || idx > 3) return;
        if (shown[idx] == value) return;
        shown[idx] = value;
        if (!value && active == idx) active = 0;
        prefs.edit().putBoolean("show_" + idx, value).apply();
        Log.i(TAG, "shortcut " + idx + " shown=" + value + " active=" + active);
        syncState(inner.initialState());
    }

    public void setShortcutValues(int idx, int normalHundredths, int nitroHundredths, int extendHundredths) {
        if (closed || idx < 1 || idx > 3) return;
        normal[idx] = clamp(normalHundredths);
        nitro[idx] = clamp(nitroHundredths);
        extend[idx] = clampExtend(extendHundredths);
        prefs.edit().putInt("normal_" + idx, normal[idx]).putInt("nitro_" + idx, nitro[idx]).putInt("extend_" + idx, extend[idx]).apply();
        Log.i(TAG, "shortcut " + idx + " normal=" + formatHundredths(normal[idx]) + " nitro=" + formatHundredths(nitro[idx]) + " extend=" + formatExtendHundredths(extend[idx]));
        syncState(inner.initialState());
    }

    /** 点击快捷球：互斥开启/关闭。当前已开该快捷则关闭回默认；否则直接切换到此快捷。 */
    public void toggleShortcut(int idx) {
        if (closed || idx < 1 || idx > 3) return;
        if (!isShortcutFeatureAvailable() || !shown[idx]) return;
        active = active == idx ? 0 : idx;
        Log.i(TAG, "toggle shortcut " + idx + " -> active=" + active);
        syncState(inner.initialState());
    }

    private void syncState(MenuState state) {
        if (closed) return;
        if (state == null) state = inner.initialState();
        boolean shortcutAllowed = isEffectivelyAvailable("workshop.shortcuts");
        boolean shortcutsOk = shortcutAllowed && boolValue(state, "workshop.shortcuts", false);
        shortcutsEnabled = shortcutsOk;
        if (!shortcutsOk && active != 0) active = 0;
        int baseNormal = 100;
        int baseNitro = 100;
        int baseExtend = 0;
        if (isEffectivelyAvailable("speed.normal.input")) {
            int p = parseHundredths(stringValue(state, "speed.normal.input"));
            if (p >= MIN) baseNormal = p;
        }
        if (isEffectivelyAvailable("speed.nitro.input")) {
            int p = parseHundredths(stringValue(state, "speed.nitro.input"));
            if (p >= MIN) baseNitro = p;
        }
        if (isEffectivelyAvailable("nitro.extend.input")) {
            int p = parseExtendHundredths(stringValue(state, "nitro.extend.input"));
            if (p >= 0) baseExtend = p;
        }
        int effNormal = baseNormal;
        int effNitro = baseNitro;
        int effExtend = baseExtend;
        if (active >= 1 && active <= 3 && shown[active] && shortcutsOk) {
            effNormal = normal[active];
            effNitro = nitro[active];
            effExtend = extend[active];
        }
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method apply = cls.getMethod("applyState", int.class, int.class, int.class);
            apply.invoke(null, effNormal, effNitro, effExtend);
        } catch (Throwable t) {
            Log.w(TAG, "sync native state failed: " + t);
        }
        notifyShortcutListeners();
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
        if (aid != null && aid.startsWith("gameplay.custom.apply.")) {
            String itemId = action.itemId();
            if ("nitro.extend.apply".equals(itemId)) {
                String raw = action.value() == null ? "" : String.valueOf(action.value()).trim();
                int v = parseExtendHundredths(raw);
                if (v < 0) {
                    if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, "氮气延长需为 0.00–5.00 秒（最多两位小数）"));
                    return;
                }
                String normalized = formatExtendHundredths(v);
                inner.invoke(new MenuAction(action.actionId(), action.itemId(), normalized), new Callback() {
                    @Override public void onResult(ActionResult result) {
                        if (result != null && result.ok()) syncState(result.state());
                        if (callback != null) callback.onResult(result);
                    }
                });
                return;
            }
            if ("speed.normal.apply".equals(itemId) || "speed.nitro.apply".equals(itemId)) {
                String raw = action.value() == null ? "" : String.valueOf(action.value()).trim();
                int v = parseHundredths(raw);
                if (v < MIN) {
                    if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, "倍率需为 1.00–2.00（最多两位小数）"));
                    return;
                }
                String normalized = formatHundredths(v);
                inner.invoke(new MenuAction(action.actionId(), action.itemId(), normalized), new Callback() {
                    @Override public void onResult(ActionResult result) {
                        if (result != null && result.ok()) syncState(result.state());
                        if (callback != null) callback.onResult(result);
                    }
                });
                return;
            }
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
        active = 0;
        try {
            Class<?> cls = Class.forName(HOOKS);
            cls.getMethod("clearAll").invoke(null);
        } catch (Throwable t) {
            Log.w(TAG, "clear native state failed: " + t);
        }
        notifyShortcutListeners();
        inner.removeListener(syncListener);
        inner.close();
    }
}
