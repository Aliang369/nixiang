package com.starry.menu.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class MenuItem {
    private final String id;
    private final ItemType type;
    private final String actionId;
    private final String iconKey;
    private final String label;
    private final String description;
    private final String tag;
    private final String badge;
    private final Object defaultValue;
    private final double min;
    private final double max;
    private final double step;
    private final String unit;
    private final int decimals;
    private final List<MenuOption> options;
    private final int maxLength;
    private final String placeholder;
    private final String buttonLabel;
    private final String inputItemId;
    private final ActionTone tone;
    private final ConfirmSpec confirm;
    private final Risk risk;
    private final List<String> requires;
    private final String unavailableReason;

    private MenuItem(Builder b) {
        this.id = b.id;
        this.type = b.type;
        this.actionId = b.actionId;
        this.iconKey = b.iconKey;
        this.label = b.label;
        this.description = b.description;
        this.tag = b.tag;
        this.badge = b.badge;
        this.defaultValue = b.defaultValue;
        this.min = b.min;
        this.max = b.max;
        this.step = b.step;
        this.unit = b.unit;
        this.decimals = b.decimals;
        this.options = Collections.unmodifiableList(new ArrayList<MenuOption>(b.options));
        this.maxLength = b.maxLength;
        this.placeholder = b.placeholder;
        this.buttonLabel = b.buttonLabel;
        this.inputItemId = b.inputItemId;
        this.tone = b.tone;
        this.confirm = b.confirm;
        this.risk = b.risk;
        this.requires = Collections.unmodifiableList(new ArrayList<String>(b.requires));
        this.unavailableReason = b.unavailableReason;
    }

    public String id() { return id; }
    public ItemType type() { return type; }
    public String actionId() { return actionId; }
    public String iconKey() { return iconKey; }
    public String label() { return label; }
    public String description() { return description; }
    public String tag() { return tag; }
    public String badge() { return badge; }
    public Object defaultValue() { return defaultValue; }
    public double min() { return min; }
    public double max() { return max; }
    public double step() { return step; }
    public String unit() { return unit; }
    public int decimals() { return decimals; }
    public List<MenuOption> options() { return options; }
    public int maxLength() { return maxLength; }
    public String placeholder() { return placeholder; }
    public String buttonLabel() { return buttonLabel; }
    public String inputItemId() { return inputItemId; }
    public ActionTone tone() { return tone; }
    public ConfirmSpec confirm() { return confirm; }
    public Risk risk() { return risk; }
    public List<String> requires() { return requires; }
    public String unavailableReason() { return unavailableReason; }

    public boolean isInteractive() {
        return type != ItemType.NOTE && type != ItemType.INPUT && actionId != null && !actionId.isEmpty();
    }

    public MenuOption option(String value) {
        for (int i = 0; i < options.size(); i++) {
            MenuOption option = options.get(i);
            if (option.value().equals(value)) {
                return option;
            }
        }
        return null;
    }

    public static Builder builder(String id, ItemType type) {
        return new Builder(id, type);
    }

    public static final class Builder {
        private final String id;
        private final ItemType type;
        private String actionId;
        private String iconKey = "spark";
        private String label = "";
        private String description = "";
        private String tag;
        private String badge;
        private Object defaultValue;
        private double min;
        private double max;
        private double step = 1;
        private String unit = "";
        private int decimals;
        private final List<MenuOption> options = new ArrayList<MenuOption>();
        private int maxLength = 32;
        private String placeholder = "";
        private String buttonLabel = "";
        private String inputItemId;
        private ActionTone tone = ActionTone.GHOST;
        private ConfirmSpec confirm;
        private Risk risk = Risk.LOW;
        private final List<String> requires = new ArrayList<String>();
        private String unavailableReason = "";

        private Builder(String id, ItemType type) {
            this.id = id;
            this.type = type;
        }

        public Builder actionId(String value) { this.actionId = value; return this; }
        public Builder iconKey(String value) { this.iconKey = value; return this; }
        public Builder label(String value) { this.label = value; return this; }
        public Builder description(String value) { this.description = value; return this; }
        public Builder tag(String value) { this.tag = value; return this; }
        public Builder badge(String value) { this.badge = value; return this; }
        public Builder defaultValue(Object value) { this.defaultValue = value; return this; }
        public Builder range(double min, double max, double step) {
            this.min = min;
            this.max = max;
            this.step = step;
            return this;
        }
        public Builder unit(String value) { this.unit = value; return this; }
        public Builder decimals(int value) { this.decimals = value; return this; }
        public Builder option(String value, String label) {
            this.options.add(new MenuOption(value, label));
            return this;
        }
        public Builder maxLength(int value) { this.maxLength = value; return this; }
        public Builder placeholder(String value) { this.placeholder = value; return this; }
        public Builder buttonLabel(String value) { this.buttonLabel = value; return this; }
        public Builder inputItemId(String value) { this.inputItemId = value; return this; }
        public Builder tone(ActionTone value) { this.tone = value; return this; }
        public Builder confirm(ConfirmSpec value) { this.confirm = value; return this; }
        public Builder risk(Risk value) { this.risk = value; return this; }
        public Builder requires(String capability) {
            if (capability != null && !capability.isEmpty()) {
                this.requires.add(capability);
            }
            return this;
        }
        public Builder unavailableReason(String value) { this.unavailableReason = value; return this; }

        public MenuItem build() {
            return new MenuItem(this);
        }
    }
}
