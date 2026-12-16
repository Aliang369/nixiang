package com.starry.menu.model;

public final class MenuOption {
    private final String value;
    private final String label;

    public MenuOption(String value, String label) {
        if (value == null || value.isEmpty()) {
            throw new IllegalArgumentException("option value is required");
        }
        if (label == null || label.isEmpty()) {
            throw new IllegalArgumentException("option label is required");
        }
        this.value = value;
        this.label = label;
    }

    public String value() {
        return value;
    }

    public String label() {
        return label;
    }
}
