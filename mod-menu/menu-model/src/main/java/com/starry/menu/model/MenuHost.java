package com.starry.menu.model;

/** Contract between the menu shell and a game adapter or local host. */
public interface MenuHost {
    HostInfo hostInfo();
    MenuManifest manifest();
    MenuState initialState();
    AccountSnapshot account();
    AccountGateway accountGateway();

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
