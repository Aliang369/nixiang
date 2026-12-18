package com.starry.menu.model;

/** 远程公告（新）：后台「远程公告（新）」下发给新 mod 菜单的只读数据。 */
public final class Announcement {
    public static final String POPUP_EVERY_OPEN = "every_open";
    public static final String POPUP_ONCE_DEVICE = "once_device";

    private final int id;
    private final String title;
    private final String content;
    private final String popupMode;
    private final int countdownSeconds;

    public Announcement(int id, String title, String content, String popupMode, int countdownSeconds) {
        this.id = id;
        this.title = title == null ? "" : title;
        this.content = content == null ? "" : content;
        this.popupMode = POPUP_ONCE_DEVICE.equals(popupMode) ? POPUP_ONCE_DEVICE : POPUP_EVERY_OPEN;
        this.countdownSeconds = Math.max(0, countdownSeconds);
    }

    public int id() { return id; }
    public String title() { return title; }
    public String content() { return content; }
    public String popupMode() { return popupMode; }
    public int countdownSeconds() { return countdownSeconds; }
    public boolean onceDevice() { return POPUP_ONCE_DEVICE.equals(popupMode); }
}
