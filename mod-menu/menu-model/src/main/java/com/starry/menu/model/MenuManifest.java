package com.starry.menu.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

public final class MenuManifest {
    private final int schemaVersion;
    private final String gameId;
    private final String gameName;
    private final String title;
    private final String subtitle;
    private final String versionLabel;
    private final List<MenuTab> tabs;
    private final Map<String, MenuItem> itemsById;

    public MenuManifest(int schemaVersion, String gameId, String gameName, String title,
                        String subtitle, String versionLabel, List<MenuTab> tabs) {
        this.schemaVersion = schemaVersion;
        this.gameId = gameId == null ? "" : gameId;
        this.gameName = gameName == null ? "" : gameName;
        this.title = title == null ? "" : title;
        this.subtitle = subtitle == null ? "" : subtitle;
        this.versionLabel = versionLabel == null ? "" : versionLabel;
        this.tabs = Collections.unmodifiableList(new ArrayList<MenuTab>(tabs));
        Map<String, MenuItem> index = new LinkedHashMap<String, MenuItem>();
        for (int t = 0; t < this.tabs.size(); t++) {
            List<MenuSection> sections = this.tabs.get(t).sections();
            for (int s = 0; s < sections.size(); s++) {
                List<MenuItem> items = sections.get(s).items();
                for (int i = 0; i < items.size(); i++) {
                    MenuItem item = items.get(i);
                    if (!index.containsKey(item.id())) {
                        index.put(item.id(), item);
                    }
                }
            }
        }
        this.itemsById = Collections.unmodifiableMap(index);
    }

    public int schemaVersion() { return schemaVersion; }
    public String gameId() { return gameId; }
    public String gameName() { return gameName; }
    public String title() { return title; }
    public String subtitle() { return subtitle; }
    public String versionLabel() { return versionLabel; }
    public List<MenuTab> tabs() { return tabs; }

    public MenuItem findItem(String id) {
        return itemsById.get(id);
    }

    public List<MenuItem> allItems() {
        return new ArrayList<MenuItem>(itemsById.values());
    }

    public List<String> validate() {
        List<String> errors = new ArrayList<String>();
        if (tabs.isEmpty()) {
            errors.add("manifest has no tabs");
        }
        Set<String> itemIds = new HashSet<String>();
        Set<String> actionIds = new HashSet<String>();
        for (int t = 0; t < tabs.size(); t++) {
            MenuTab tab = tabs.get(t);
            if (isEmpty(tab.id())) errors.add("tab id is required");
            if (isEmpty(tab.label())) errors.add("tab label is required: " + tab.id());
            for (int s = 0; s < tab.sections().size(); s++) {
                MenuSection section = tab.sections().get(s);
                if (isEmpty(section.id())) errors.add("section id is required in " + tab.id());
                if (isEmpty(section.title())) errors.add("section title is required: " + section.id());
                for (int i = 0; i < section.items().size(); i++) {
                    MenuItem item = section.items().get(i);
                    String prefix = "item " + item.id() + ": ";
                    if (isEmpty(item.id())) {
                        errors.add("item id is required in " + section.id());
                        continue;
                    }
                    if (!itemIds.add(item.id())) errors.add(prefix + "duplicate item id");
                    if (isEmpty(item.label())) errors.add(prefix + "label is required");
                    if (item.type() != ItemType.NOTE && item.type() != ItemType.INPUT
                            && item.type() != ItemType.DROPDOWN && isEmpty(item.actionId())) {
                        errors.add(prefix + "actionId is required");
                    }
                    if (!isEmpty(item.actionId()) && !actionIds.add(item.actionId())) {
                        errors.add(prefix + "duplicate actionId " + item.actionId());
                    }
                    validateItem(item, prefix, errors);
                    if (!isEmpty(item.inputItemId())) {
                        MenuItem bound = findItem(item.inputItemId());
                        if (bound == null || (bound.type() != ItemType.INPUT && bound.type() != ItemType.DROPDOWN)) {
                            errors.add(prefix + "inputItemId must reference an input or dropdown item");
                        }
                    }
                }
            }
        }
        return errors;
    }

    private static void validateItem(MenuItem item, String prefix, List<String> errors) {
        switch (item.type()) {
            case TOGGLE:
                if (!(item.defaultValue() instanceof Boolean)) {
                    errors.add(prefix + "toggle default must be boolean");
                }
                break;
            case SLIDER:
                if (!(item.max() > item.min())) errors.add(prefix + "slider max must be greater than min");
                if (!(item.step() > 0)) errors.add(prefix + "slider step must be positive");
                if (!(item.defaultValue() instanceof Number)) {
                    errors.add(prefix + "slider default must be numeric");
                } else {
                    double value = ((Number) item.defaultValue()).doubleValue();
                    if (value < item.min() || value > item.max()) {
                        errors.add(prefix + "slider default out of range");
                    }
                }
                if (item.decimals() < 0 || item.decimals() > 3) {
                    errors.add(prefix + "slider decimals out of range");
                }
                break;
            case CHOICE:
                if (item.options().size() < 2) errors.add(prefix + "choice needs at least two options");
                if (!(item.defaultValue() instanceof String)) {
                    errors.add(prefix + "choice default must be string");
                } else if (item.option((String) item.defaultValue()) == null) {
                    errors.add(prefix + "choice default is not an option");
                }
                Set<String> values = new HashSet<String>();
                for (int i = 0; i < item.options().size(); i++) {
                    if (!values.add(item.options().get(i).value())) {
                        errors.add(prefix + "duplicate option value");
                    }
                }
                break;
            case DROPDOWN:
                if (item.options().size() < 2) errors.add(prefix + "dropdown needs at least two options");
                if (!(item.defaultValue() instanceof String)) {
                    errors.add(prefix + "dropdown default must be string");
                } else if (item.option((String) item.defaultValue()) == null) {
                    errors.add(prefix + "dropdown default is not an option");
                }
                Set<String> dropdownValues = new HashSet<String>();
                for (int i = 0; i < item.options().size(); i++) {
                    if (!dropdownValues.add(item.options().get(i).value())) {
                        errors.add(prefix + "duplicate option value");
                    }
                }
                break;
            case INPUT:
                if (!(item.defaultValue() instanceof String)) {
                    errors.add(prefix + "input default must be string");
                }
                if (item.maxLength() <= 0) errors.add(prefix + "input maxLength must be positive");
                break;
            case ACTION:
                if (isEmpty(item.buttonLabel())) errors.add(prefix + "buttonLabel is required");
                break;
            case NOTE:
                break;
            default:
                errors.add(prefix + "unknown type");
        }
    }

    private static boolean isEmpty(String value) {
        return value == null || value.trim().isEmpty();
    }
}
