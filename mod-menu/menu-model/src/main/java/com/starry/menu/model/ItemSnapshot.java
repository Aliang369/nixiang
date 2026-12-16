package com.starry.menu.model;

public final class ItemSnapshot {
    private final Object value;
    private final ItemStatus status;
    private final String message;

    public ItemSnapshot(Object value, ItemStatus status, String message) {
        this.value = value;
        this.status = status == null ? ItemStatus.IDLE : status;
        this.message = message == null ? "" : message;
    }

    public Object value() { return value; }
    public ItemStatus status() { return status; }
    public String message() { return message; }
}
