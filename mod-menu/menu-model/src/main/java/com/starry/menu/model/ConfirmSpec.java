package com.starry.menu.model;

public final class ConfirmSpec {
    private final String title;
    private final String text;
    private final String confirmLabel;
    private final boolean danger;

    public ConfirmSpec(String title, String text, String confirmLabel, boolean danger) {
        this.title = title;
        this.text = text;
        this.confirmLabel = confirmLabel;
        this.danger = danger;
    }

    public String title() {
        return title;
    }

    public String text() {
        return text;
    }

    public String confirmLabel() {
        return confirmLabel;
    }

    public boolean danger() {
        return danger;
    }
}
