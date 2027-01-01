package com.starry.menu.ui;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;

import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.Announcement;
import com.starry.menu.model.Capabilities;
import com.starry.menu.model.ErrorCode;
import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.FeatureUnlockResult;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.InvokeError;
import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuState;
import com.starry.menu.model.MenuStateMachine;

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
                    if (machine.applyState(state)) {
                        syncDraftsFromState();
                        dispatchDataChanged();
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
        MenuWindowRender.install(context);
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
    public AccountGateway accountGateway() { return host.accountGateway(); }
    public MenuStateMachine machine() { return machine; }

    public boolean areAnnouncementsLoaded() { return host.areAnnouncementsLoaded(); }

    public List<Announcement> pendingAnnouncements() { return host.pendingAnnouncements(); }

    public void markAnnouncementSeen(Announcement announcement) { host.markAnnouncementSeen(announcement); }

    public void setAnnouncementListener(MenuHost.AnnouncementListener listener) {
        host.setAnnouncementListener(listener);
    }

    public boolean isAvailable(MenuItem item) {
        if (item == null) return false;
        if (!machine.isAvailable(item, hostInfo.capabilities())) return false;
        if (item.type() != ItemType.NOTE && (isItemLoginLocked(item) || isItemRuleLocked(item))) return false;
        return host.isFeatureAllowed(item);
    }

    public boolean isGameStopped() {
        return host.isGameStopped();
    }

    public boolean isLoggedIn() {
        return account != null && account.loggedIn();
    }

    /** 账号登录模式下未登录账号（且游戏未停止）：全部非说明功能项禁止使用；停止游戏优先。 */
    public boolean isLoginRequired() {
        return !host.isGameStopped() && host.isAccountLoginMode() && !isLoggedIn();
    }

    public FeatureRule featureRule(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE) return FeatureRule.free();
        FeatureRule rule = host.featureRule(item);
        return rule == null ? FeatureRule.free() : rule;
    }

    public boolean isFeatureReleased(MenuItem item) {
        return item == null || item.type() == ItemType.NOTE || host.isFeatureReleased(item);
    }

    /** 后台在已发布版本中取消勾选放行：与停止游戏共用「禁止使用」只读行样式。 */
    public boolean isItemForbiddenByPolicy(MenuItem item) {
        return item != null && item.type() != ItemType.NOTE && host.isFeatureDisabledByPolicy(item);
    }

    /** 版本本身不可用（待审核/审核未通过/已停用）：只读锁定行，角标「当前不可用」。 */
    public boolean isItemVersionBlocked(MenuItem item) {
        return item != null && item.type() != ItemType.NOTE && host.isFeatureVersionBlocked(item);
    }

    public String itemVersionBlockLabel(MenuItem item) {
        String label = host.featureVersionBlockLabel(item);
        return label == null ? "" : label;
    }

    public boolean isFeatureRuleSatisfied(MenuItem item) {
        return item == null || item.type() == ItemType.NOTE || host.isFeatureRuleSatisfied(item);
    }

    /** 未登录且该功能需要账号（游戏为账号登录模式，或功能本身是会员/定制/积分）：行内显示「登录解锁 ›」。 */
    public boolean isItemLoginLocked(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE || host.isGameStopped()) return false;
        if (isLoggedIn()) return false;
        if (host.isAccountLoginMode()) return true;
        return !featureRule(item).isFree() && isFeatureReleased(item);
    }

    /** 已登录但会员等级/定制账号/积分解锁未满足：行内按规则显示会员专属/定制专属/积分解锁。 */
    public boolean isItemRuleLocked(MenuItem item) {
        if (item == null || item.type() == ItemType.NOTE || host.isGameStopped()) return false;
        if (!isLoggedIn()) return false;
        FeatureRule rule = featureRule(item);
        if (rule.isFree()) return false;
        if (!isFeatureReleased(item)) return false;
        return !isFeatureRuleSatisfied(item);
    }

    /** 顶部登录提示条：未登录且游戏为账号登录模式，或存在需要账号的会员/定制/积分功能。 */
    public boolean shouldShowLoginBanner() {
        if (host.isGameStopped() || isLoggedIn()) return false;
        if (host.isAccountLoginMode()) return true;
        List<MenuItem> items = manifest.allItems();
        for (int i = 0; i < items.size(); i++) {
            MenuItem item = items.get(i);
            if (item.type() != ItemType.NOTE && !featureRule(item).isFree() && isFeatureReleased(item)) return true;
        }
        return false;
    }

    public int currentPoints() {
        return account == null ? 0 : account.points();
    }

    public void requestPointsUnlock(MenuItem item, MenuHost.FeatureUnlockCallback callback) {
        if (item == null || item.type() == ItemType.NOTE) {
            if (callback != null) callback.onResult(FeatureUnlockResult.failure(""));
            return;
        }
        host.unlockFeatureWithPoints(item, callback);
    }

    public String blockedReason(MenuItem item) {
        if (item == null) return "";
        if (!machine.isAvailable(item, hostInfo.capabilities())) return "";
        String reason = host.featureBlockedReason(item);
        return reason == null ? "" : reason;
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

    /** 下拉选择只改草稿，点绑定「应用」才提交（同输入框的草稿语义）。 */
    public void updateDropdownDraft(MenuItem dropdownItem, String value) {
        if (dropdownItem == null) return;
        drafts.put(dropdownItem.id(), value == null ? "" : value);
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
