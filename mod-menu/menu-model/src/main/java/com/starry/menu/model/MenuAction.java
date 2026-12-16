package com.starry.menu.model;

public final class MenuAction {
    private final String actionId;
    private final String itemId;
    private final Object value;

    public MenuAction(String actionId, String itemId, Object value) {
        this.actionId = actionId;
        this.itemId = itemId;
        this.value = value;
    }

    public String actionId() { return actionId; }
    public String itemId() { return itemId; }
    public Object value() { return value; }
}
