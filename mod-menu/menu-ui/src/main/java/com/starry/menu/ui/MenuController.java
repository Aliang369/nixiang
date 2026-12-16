package com.starry.menu.ui;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.Capabilities;
import com.starry.menu.model.ErrorCode;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.InvokeError;
import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuPreferenceKeys;
import com.starry.menu.model.MenuState;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.ui.theme.GlassTier;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Binds a manifest and a host to the shell views; owns busy/result/notice state. */
public final class MenuController {
    public enum ToastTone { SUCCESS, ERROR, INFO }

    public interface Listener {
        void onMenuDataChanged();
        void onItemStateChanged(String itemId);
        void onNoticeChanged();
        void onPreferencesChanged(GlassTier tier, boolean reduceMotion);
        void onToast(String message, ToastTone tone);
    }

    private static final long INVOKE_TIMEOUT_MS = 10000L;

    private final Context context;
    private final MenuHost host;
    private final HostInfo hostInfo;
    private final MenuManifest manifest;
    private final MenuStateMachine machine;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final Map<String, String> drafts = new HashMap<String, String>();
    private final Map<String, Integer> generations = new HashMap<String, Integer>();
    private final Map<String, Runnable> timeoutTasks = new HashMap<String, Runnable>();
    private Listener listener;
    private AccountSnapshot account;
    private String focusedInputId;
    private String noticeTitle = "";
    private String noticeText = "";
    private boolean hasNotice;
    private int generationCounter;
    private boolean closed;

    private final MenuHost.Listener hostListener = new MenuHost.Listener() {
        @Override
        public void onStateChanged(final MenuState state) {
            mainHandler.post(new Runnable() {
                @Override
                public void run() {
                    if (closed) return;
                    GlassTier beforeTier = currentTier();
                    boolean beforeMotion = reduceMotion();
                    if (machine.applyState(state)) {
                        syncDraftsFromState();
                        dispatchDataChanged();
                        dispatchPreferencesIfChanged(beforeTier, beforeMotion);
                    }
                }
            });
        }

        @Override
        public void onAccountChanged(final AccountSnapshot snapshot) {
            mainHandler.post(new Runnable() {
                @Override
                public void run() {
                    if (closed) return;
                    account = snapshot;
                    dispatchDataChanged();
                }
            });
        }
    };

    public MenuController(Context context, MenuHost host) {
        this.context = context.getApplicationContext();
        this.host = host;
        this.hostInfo = host.hostInfo();
        this.manifest = host.manifest();
        this.account = host.account();
        this.machine = new MenuStateMachine(manifest, host.initialState());
        host.addListener(hostListener);
        syncDraftsFromState();
    }

    public void setListener(Listener value) {
        this.listener = value;
    }

    public MenuManifest manifest() { return manifest; }
    public HostInfo hostInfo() { return hostInfo; }
    public AccountSnapshot account() { return account; }
    public MenuStateMachine machine() { return machine; }

    public GlassTier currentTier() {
        MenuItem item = manifest.findItem(MenuPreferenceKeys.GLASS_TIER);
        Object value = item == null ? null : machine.valueOf(item);
        return GlassTier.fromKey(value == null ? MenuPreferenceKeys.GLASS_STANDARD : String.valueOf(value));
    }

    public boolean reduceMotion() {
        MenuItem item = manifest.findItem(MenuPreferenceKeys.REDUCE_MOTION);
        return item != null && Boolean.TRUE.equals(machine.valueOf(item));
    }

    public String profileName() {
        MenuItem item = manifest.findItem(MenuPreferenceKeys.PROFILE_NAME);
        if (item == null) return "";
        String draft = drafts.get(item.id());
        if (draft != null && !draft.trim().isEmpty()) return draft.trim();
        Object value = machine.valueOf(item);
        return value == null ? "" : String.valueOf(value);
    }

    public boolean isAvailable(MenuItem item) {
        return machine.isAvailable(item, hostInfo.capabilities());
    }

    public boolean isBusy(String itemId) {
        return machine.isInFlight(itemId);
    }

    public ItemStatus statusOf(String itemId) {
        return machine.statusOf(itemId);
    }

    public String messageOf(String itemId) {
        return machine.messageOf(itemId);
    }

    public Object valueOf(MenuItem item) {
        return machine.valueOf(item);
    }

    public boolean hasNotice() { return hasNotice; }
    public String noticeTitle() { return noticeTitle; }
    public String noticeText() { return noticeText; }

    public void dismissNotice() {
        if (!hasNotice) return;
        hasNotice = false;
        noticeTitle = "";
        noticeText = "";
        if (listener != null) listener.onNoticeChanged();
    }

    public String draftValue(MenuItem inputItem) {
        if (inputItem == null) return "";
        if (drafts.containsKey(inputItem.id())) return drafts.get(inputItem.id());
        Object value = machine.valueOf(inputItem);
        return value == null ? "" : String.valueOf(value);
    }

    public void updateDraft(MenuItem inputItem, String text) {
        if (inputItem == null) return;
        String safe = text == null ? "" : text;
        if (safe.length() > inputItem.maxLength()) safe = safe.substring(0, inputItem.maxLength());
        drafts.put(inputItem.id(), safe);
    }

    public void setFocusedInput(String itemId) {
        focusedInputId = itemId;
    }

    public void clearFocusedInput(String itemId) {
        if (itemId != null && itemId.equals(focusedInputId)) {
            focusedInputId = null;
        }
    }

    public void requestToggle(MenuItem item) {
        if (item == null || isBusy(item.id()) || !isAvailable(item)) return;
        boolean next = !Boolean.TRUE.equals(machine.valueOf(item));
        invoke(item, next, item.actionId());
    }

    public void requestChoice(MenuItem item, String value) {
        if (item == null || isBusy(item.id()) || !isAvailable(item)) return;
        String current = String.valueOf(machine.valueOf(item));
        if (value == null || value.equals(current)) return;
        invoke(item, value, item.actionId());
    }

    public void previewSlider(MenuItem item, double value) {
        if (item == null) return;
        machine.previewSlider(item, value);
    }

    public void requestSliderCommit(MenuItem item, double value) {
        if (item == null || isBusy(item.id()) || !isAvailable(item)) return;
        double clamped = MenuStateMachine.clampSlider(item, value);
        invoke(item, clamped, item.actionId());
    }

    public void requestAction(MenuItem item) {
        if (item == null || isBusy(item.id()) || !isAvailable(item)) return;
        Object value = null;
        if (item.inputItemId() != null) {
            MenuItem input = manifest.findItem(item.inputItemId());
            value = draftValue(input);
        }
        invoke(item, value, item.actionId());
    }

    public int activeFeatureCount() {
        int active = 0;
        for (int t = 0; t < manifest.tabs().size(); t++) {
            MenuTab tab = manifest.tabs().get(t);
            if (!MenuTabIds.GAMEPLAY.equals(tab.id())) continue;
            for (int s = 0; s < tab.sections().size(); s++) {
                List<MenuItem> items = tab.sections().get(s).items();
                for (int i = 0; i < items.size(); i++) {
                    MenuItem item = items.get(i);
                    Object v = machine.valueOf(item);
                    if (item.type() == ItemType.TOGGLE && Boolean.TRUE.equals(v)) active++;
                    if (item.type() == ItemType.SLIDER && v instanceof Number
                            && ((Number) v).doubleValue() > item.min()) active++;
                }
            }
        }
        return active;
    }

    public int totalFeatureCount() {
        int total = 0;
        for (int t = 0; t < manifest.tabs().size(); t++) {
            MenuTab tab = manifest.tabs().get(t);
            if (!MenuTabIds.GAMEPLAY.equals(tab.id())) continue;
            for (int s = 0; s < tab.sections().size(); s++) {
                List<MenuItem> items = tab.sections().get(s).items();
                for (int i = 0; i < items.size(); i++) {
                    ItemType type = items.get(i).type();
                    if (type == ItemType.TOGGLE || type == ItemType.SLIDER) total++;
                }
            }
        }
        return total;
    }

    private void invoke(final MenuItem item, final Object value, final String actionId) {
        if (!machine.begin(item, hostInfo.capabilities())) return;
        final int gen = nextGeneration(item.id());
        if (item.type() == ItemType.SLIDER) {
            machine.previewSlider(item, value);
        }
        if (listener != null) listener.onItemStateChanged(item.id());

        final Runnable timeout = new Runnable() {
            @Override
            public void run() {
                if (closed || gen != generationOf(item.id()) || !machine.isInFlight(item.id())) return;
                ActionResult failure = ActionResult.failure(ErrorCode.TIMEOUT,
                        context.getString(R.string.menu_timeout_message));
                handleResult(item, value, failure, gen);
            }
        };
        timeoutTasks.put(item.id(), timeout);
        mainHandler.postDelayed(timeout, INVOKE_TIMEOUT_MS);

        host.invoke(new MenuAction(actionId, item.id(), value), new MenuHost.Callback() {
            @Override
            public void onResult(final ActionResult result) {
                mainHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        if (closed || gen != generationOf(item.id())) return;
                        Runnable pending = timeoutTasks.remove(item.id());
                        if (pending != null) mainHandler.removeCallbacks(pending);
                        handleResult(item, value, result, gen);
                    }
                });
            }
        });
    }

    private void handleResult(MenuItem item, Object submitted, ActionResult result, int gen) {
        if (gen != generationOf(item.id()) || !machine.isInFlight(item.id())) return;
        Runnable pending = timeoutTasks.remove(item.id());
        if (pending != null) mainHandler.removeCallbacks(pending);
        GlassTier beforeTier = currentTier();
        boolean beforeMotion = reduceMotion();
        ActionResult applied = machine.applyResult(item, submitted, result);
        syncDraftsFromState();
        account = host.account();
        if (applied.ok()) {
            hasNotice = false;
            noticeTitle = "";
            noticeText = "";
            String message = applied.message();
            if (message == null || message.trim().isEmpty()) {
                message = context.getString(R.string.menu_toast_applied);
            }
            dispatchDataChanged();
            dispatchPreferencesIfChanged(beforeTier, beforeMotion);
            if (listener != null) {
                listener.onNoticeChanged();
                listener.onToast(message, ToastTone.SUCCESS);
            }
        } else {
            InvokeError error = applied.error();
            String code = error == null ? ErrorCode.INTERNAL.name() : error.code().name();
            String message = error == null ? "" : error.message();
            String detail = message == null || message.isEmpty() ? code : code + " · " + message;
            hasNotice = true;
            noticeTitle = context.getString(R.string.menu_notice_error_title);
            noticeText = detail;
            dispatchDataChanged();
            if (listener != null) {
                listener.onNoticeChanged();
                listener.onToast(context.getString(R.string.menu_toast_error_prefix) + detail, ToastTone.ERROR);
            }
        }
    }

    private void syncDraftsFromState() {
        List<MenuItem> items = manifest.allItems();
        for (int i = 0; i < items.size(); i++) {
            MenuItem item = items.get(i);
            if (item.type() != ItemType.INPUT) continue;
            if (item.id().equals(focusedInputId)) continue;
            Object value = machine.valueOf(item);
            drafts.put(item.id(), value == null ? "" : String.valueOf(value));
        }
    }

    private void dispatchDataChanged() {
        if (listener != null) listener.onMenuDataChanged();
    }

    private void dispatchPreferencesIfChanged(GlassTier beforeTier, boolean beforeMotion) {
        GlassTier tier = currentTier();
        boolean motion = reduceMotion();
        if (tier != beforeTier || motion != beforeMotion) {
            if (listener != null) listener.onPreferencesChanged(tier, motion);
        }
    }

    private int nextGeneration(String itemId) {
        generationCounter++;
        generations.put(itemId, generationCounter);
        return generationCounter;
    }

    private int generationOf(String itemId) {
        Integer value = generations.get(itemId);
        return value == null ? 0 : value;
    }

    public void close() {
        if (closed) return;
        closed = true;
        for (Runnable runnable : new ArrayList<Runnable>(timeoutTasks.values())) {
            mainHandler.removeCallbacks(runnable);
        }
        timeoutTasks.clear();
        host.removeListener(hostListener);
        host.close();
    }
}
