package com.starry.menu.model;

/** Host capability identifiers exchanged between the menu shell and an adapter. */
public final class Capabilities {
    public static final String STATE_READ = "state.read";
    public static final String STATE_EVENTS = "state.events";
    public static final String ACTION_INVOKE = "action.invoke";
    public static final String UI_CLOSE = "ui.close";
    public static final String SETTINGS_PERSIST = "settings.persist";

    private Capabilities() {
    }
}
