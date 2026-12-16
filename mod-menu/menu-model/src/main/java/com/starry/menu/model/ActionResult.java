package com.starry.menu.model;

public final class ActionResult {
    private final boolean ok;
    private final MenuState state;
    private final String message;
    private final InvokeError error;

    private ActionResult(boolean ok, MenuState state, String message, InvokeError error) {
        this.ok = ok;
        this.state = state;
        this.message = message == null ? "" : message;
        this.error = error;
    }

    public static ActionResult success(MenuState state, String message) {
        return new ActionResult(true, state, message, null);
    }

    public static ActionResult failure(ErrorCode code, String message) {
        return new ActionResult(false, null, "", new InvokeError(code, message));
    }

    public boolean ok() { return ok; }
    public MenuState state() { return state; }
    public String message() { return message; }
    public InvokeError error() { return error; }
}
