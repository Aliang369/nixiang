package com.starry.menu.model;

/** Account operations used by the account landing page and the login/register window. */
public interface AccountGateway {
    void sendCode(String email, Callback callback);
    void login(String account, String password, Callback callback);
    void register(String username, String email, String code, String password, Callback callback);
    void logout(Callback callback);

    interface Callback {
        void onResult(AccountResult result);
    }
}
