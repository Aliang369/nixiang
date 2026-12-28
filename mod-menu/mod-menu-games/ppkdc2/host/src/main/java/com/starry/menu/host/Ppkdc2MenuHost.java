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
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.CopyOnWriteArrayList;

/** 包装模板 LocalMenuHost：校验两个车速输入、仲裁默认/快捷档位并同步 native。 */
public final class Ppkdc2MenuHost implements MenuHost {
    private static final String TAG = "Ppkdc2MenuHost";
    private static final String HOOKS = "com.starry.magic.ppkdc2.Ppkdc2Hooks";
    private static final String PREFS = "ppkdc2_shortcuts";
    private static final String ITEM_PROB_PREFS = "ppkdc2_item_probs";
    private static final int MIN = 100;
    private static final int MAX = 200;
    /** 氮气延长输入上限：5.00 秒，以百分之一秒存储（0..500）。 */
    private static final int EXTEND_MAX = 500;
    private final LocalMenuHost inner;
    private final SharedPreferences prefs;
    private final SharedPreferences itemProbPrefs;
    private final LinkedHashMap<Integer, Integer> itemProbs = new LinkedHashMap<Integer, Integer>();
    private boolean closed;
    /** 当前生效快捷：0=无（用游戏功能默认配置），1..3=快捷编号。不持久化，进程重启默认关闭。 */
    private int active = 0;
    private boolean shortcutsEnabled = false;
    private final boolean[] shown = new boolean[4];
    private final int[] normal = new int[4];
    private final int[] nitro = new int[4];
    private final int[] extend = new int[4];
    @SuppressWarnings("unchecked")
    private final Map<Integer, Integer>[] shortcutItemProbs = new Map[4];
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
            shortcutItemProbs[i] = new LinkedHashMap<Integer, Integer>();
        }
        loadShortcutItemProbs();
        this.itemProbPrefs = context.getApplicationContext().getSharedPreferences(ITEM_PROB_PREFS, Context.MODE_PRIVATE);
        loadItemProbs();
        inner.addListener(syncListener);
        syncState(inner.initialState());
    }

    public static int clamp(int v) { return v < MIN ? MIN : (v > MAX ? MAX : v); }

    public static int clampPct(int v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }

    public Map<Integer, Integer> shortcutItemProbs(int idx) {
        return idx >= 1 && idx <= 3 ? shortcutItemProbs[idx] : new LinkedHashMap<Integer, Integer>();
    }

    private void loadShortcutItemProbs() {
        try {
            Map<String, ?> all = prefs.getAll();
            for (Map.Entry<String, ?> e : all.entrySet()) {
                String k = e.getKey();
                if (k == null || !k.startsWith("sp_")) continue;
                String[] parts = k.split("_");
                if (parts.length != 3) continue;
                try {
                    int idx = Integer.parseInt(parts[1]);
                    int id = Integer.parseInt(parts[2]);
                    if (idx < 1 || idx > 3 || id <= 0) continue;
                    Object v = e.getValue();
                    if (!(v instanceof Number)) continue;
                    int pct = clampPct(((Number) v).intValue());
                    if (pct > 0) shortcutItemProbs[idx].put(id, pct);
                } catch (Throwable ignored) { }
            }
        } catch (Throwable t) {
            Log.w(TAG, "load shortcut item probs failed: " + t);
        }
    }

    public void setShortcutItemProb(int idx, int itemId, int pct) {
        if (closed || idx < 1 || idx > 3 || itemId <= 0) return;
        if (!isItemProbFeatureAllowed()) return;
        int v = clampPct(pct);
        if (v <= 0) {
            shortcutItemProbs[idx].remove(itemId);
            prefs.edit().remove("sp_" + idx + "_" + itemId).apply();
        } else {
            shortcutItemProbs[idx].put(itemId, v);
            prefs.edit().putInt("sp_" + idx + "_" + itemId, v).apply();
        }
        Log.i(TAG, "shortcut " + idx + " item=" + itemId + " pct=" + v);
        syncState(inner.initialState());
    }

    public void clearShortcutItemProbs(int idx) {
        if (closed || idx < 1 || idx > 3) return;
        shortcutItemProbs[idx].clear();
        SharedPreferences.Editor ed = prefs.edit();
        for (String k : prefs.getAll().keySet()) {
            if (k != null && k.startsWith("sp_" + idx + "_")) ed.remove(k);
        }
        ed.apply();
        syncState(inner.initialState());
    }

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

    private String itemLabel(String value) {
        MenuItem sel = inner.manifest().findItem("itemprob.select");
        if (sel != null) {
            MenuOption o = sel.option(value);
            if (o != null) return o.label();
        }
        return value;
    }

    private void loadItemProbs() {
        itemProbs.clear();
        try {
            Map<String, ?> all = itemProbPrefs.getAll();
            for (Map.Entry<String, ?> e : all.entrySet()) {
                String k = e.getKey();
                if (k == null || !k.startsWith("p_")) continue;
                Object v = e.getValue();
                if (!(v instanceof Number)) continue;
                int pct = ((Number) v).intValue();
                if (pct <= 0 || pct > 100) continue;
                try {
                    int id = Integer.parseInt(k.substring(2));
                    if (id > 0) itemProbs.put(id, pct);
                } catch (Throwable ignored) { }
            }
        } catch (Throwable t) {
            Log.w(TAG, "load item probs failed: " + t);
        }
    }

    /** 道具概率功能是否被后台放行（选择道具 + 概率权重 两个功能项都要放行）。 */
    public boolean isItemProbFeatureAllowed() {
        return !closed && isEffectivelyAvailable("itemprob.select") && isEffectivelyAvailable("itemprob.percent.input");
    }

    private void pushItemProbs() {
        int[] ids;
        int[] ws;
        boolean allowed = isItemProbFeatureAllowed();
        boolean useShortcut = allowed && shortcutsEnabled && active >= 1 && active <= 3 && shown[active]
                && shortcutItemProbs[active] != null && !shortcutItemProbs[active].isEmpty();
        if (!allowed) {
            ids = new int[0];
            ws = new int[0];
        } else if (useShortcut) {
            int n = shortcutItemProbs[active].size();
            ids = new int[n];
            ws = new int[n];
            int k = 0;
            for (Map.Entry<Integer, Integer> e : shortcutItemProbs[active].entrySet()) {
                ids[k] = e.getKey().intValue();
                ws[k] = e.getValue().intValue();
                k++;
            }
        } else {
            int n = itemProbs.size();
            ids = new int[n];
            ws = new int[n];
            int k = 0;
            for (Map.Entry<Integer, Integer> e : itemProbs.entrySet()) {
                ids[k] = e.getKey().intValue();
                ws[k] = e.getValue().intValue();
                k++;
            }
        }
        try {
            Class<?> cls = Class.forName(HOOKS);
            Method m = cls.getMethod("applyItemProbs", int[].class, int[].class);
            m.invoke(null, ids, ws);
        } catch (Throwable t) {
            Log.w(TAG, "sync item probs failed: " + t);
        }
        Log.i(TAG, "item probs synced count=" + ids.length + " shortcut=" + useShortcut);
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
        pushItemProbs();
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
        if ("gameplay.itemprob.select.apply".equals(aid)) {
            String value = action.value() == null ? "" : String.valueOf(action.value()).trim();
            inner.invoke(new MenuAction("gameplay.itemprob.select", "itemprob.select", value), new Callback() {
                @Override public void onResult(ActionResult result) {
                    if (result != null && result.ok()) syncState(result.state());
                    if (callback != null) callback.onResult(result);
                }
            });
            return;
        }
        if ("gameplay.itemprob.reset".equals(aid)) {
            itemProbs.clear();
            itemProbPrefs.edit().clear().apply();
            pushItemProbs();
            if (callback != null) callback.onResult(ActionResult.success(inner.initialState(), "已清空道具概率设置"));
            return;
        }
        if ("gameplay.custom.apply.itemprob".equals(aid)) {
            if (!isItemProbFeatureAllowed()) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.UNAVAILABLE, "道具概率功能未放行"));
                return;
            }
            String raw = action.value() == null ? "" : String.valueOf(action.value()).trim();
            if (!raw.matches("\\d{1,3}")) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, "概率权重需为 0–100 的整数"));
                return;
            }
            int pct = Integer.parseInt(raw);
            if (pct < 0 || pct > 100) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, "概率权重需为 0–100 的整数"));
                return;
            }
            String sel = stringValue(inner.initialState(), "itemprob.select");
            int itemId = -1;
            try { itemId = Integer.parseInt(sel); } catch (Throwable ignored) { }
            if (itemId <= 0) {
                if (callback != null) callback.onResult(ActionResult.failure(ErrorCode.INVALID_ARGUMENT, "请先选择道具"));
                return;
            }
            if (pct == 0) {
                itemProbs.remove(itemId);
                itemProbPrefs.edit().remove("p_" + itemId).apply();
            } else {
                itemProbs.put(itemId, pct);
                itemProbPrefs.edit().putInt("p_" + itemId, pct).apply();
            }
            pushItemProbs();
            final String label0 = itemLabel(sel);
            final int pctFinal = pct;
            inner.invoke(new MenuAction(action.actionId(), action.itemId(), String.valueOf(pct)), new Callback() {
                @Override public void onResult(ActionResult result) {
                    if (result != null && result.ok()) syncState(result.state());
                    if (callback != null) {
                        if (result != null && result.ok()) {
                            callback.onResult(ActionResult.success(result.state(), "已设置 " + label0 + " 权重 " + pctFinal + "%"));
                        } else {
                            callback.onResult(result);
                        }
                    }
                }
            });
            return;
        }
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
