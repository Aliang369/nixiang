package com.starry.menu.model;

import java.util.Collections;
import java.util.List;

/** Contract between the menu shell and a game adapter or local host. */
public interface MenuHost {
    HostInfo hostInfo();
    MenuManifest manifest();
    MenuState initialState();
    AccountSnapshot account();
    AccountGateway accountGateway();

    /** 原生菜单按清单版本的放行结果；未接入审核的宿主默认放行。 */
    default boolean isFeatureAllowed(MenuItem item) { return true; }

    /** 后台审核放行（不含账号规则）：用来区分「该功能未放行」与「会员/定制/积分锁定」。 */
    default boolean isFeatureReleased(MenuItem item) { return isFeatureAllowed(item); }

    /** 已发布版本中后台明确取消了该功能的放行勾选（客户端按「禁止使用」样式处理）。 */
    default boolean isFeatureDisabledByPolicy(MenuItem item) { return false; }

    /** 当前版本本身不可用（待审核 / 审核未通过 / 已停用）：只读锁定行 + 「当前不可用」角标。 */
    default boolean isFeatureVersionBlocked(MenuItem item) { return false; }

    /** 版本不可用锁定行右侧提示（如「版本停用」）。 */
    default String featureVersionBlockLabel(MenuItem item) { return ""; }

    /** 功能解锁规则（会员专属 / 定制专属 / 积分解锁）；默认免费。 */
    default FeatureRule featureRule(MenuItem item) { return FeatureRule.free(); }

    /** 登录账号是否满足该功能的解锁规则（免费恒为 true）。 */
    default boolean isFeatureRuleSatisfied(MenuItem item) { return true; }

    /** 积分解锁购买（服务端扣社区积分并记录本地日志）；结果在主线程回调。 */
    default void unlockFeatureWithPoints(MenuItem item, FeatureUnlockCallback callback) {
        if (callback != null) callback.onResult(FeatureUnlockResult.failure(""));
    }

    interface FeatureUnlockCallback {
        void onResult(FeatureUnlockResult result);
    }

    /** 被门控时展示的短原因；空串表示无。 */
    default String featureBlockedReason(MenuItem item) { return ""; }

    /** 后台「停止游戏」总开关：整款游戏全部功能不可用。 */
    default boolean isGameStopped() { return false; }

    /** 后台「登录模式」：true=账号登录模式（未登录账号时全部功能禁止使用）。 */
    default boolean isAccountLoginMode() { return false; }

    /** 远程公告（新）：本进程是否已成功拉取过一次当前游戏生效公告。 */
    default boolean areAnnouncementsLoaded() { return true; }

    /** 远程公告（新）：本次应展示的生效公告（服务端已按时间/范围/排序筛好；这里再滤掉本机已读的 once_device）。 */
    default List<Announcement> pendingAnnouncements() { return Collections.emptyList(); }

    /** 远程公告（新）：公告关闭后记录 once_device 已读。 */
    default void markAnnouncementSeen(Announcement announcement) { }

    /** 远程公告（新）：公告数据到达通知（主线程回调）。 */
    default void setAnnouncementListener(AnnouncementListener listener) { }

    interface AnnouncementListener {
        void onAnnouncementsChanged();
    }

    /** Executes one whitelisted action. The callback is invoked on the main thread. */
    void invoke(MenuAction action, Callback callback);

    void addListener(Listener listener);
    void removeListener(Listener listener);

    /** Releases host resources when the menu shell is detached. */
    void close();

    interface Callback {
        void onResult(ActionResult result);
    }

    interface Listener {
        void onStateChanged(MenuState state);
        void onAccountChanged(AccountSnapshot account);
    }
}
