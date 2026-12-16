package com.starry.menu.model;

import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.Map;

public final class MenuState {
    private final long revision;
    private final Map<String, ItemSnapshot> items;

    public MenuState(long revision, Map<String, ItemSnapshot> items) {
        this.revision = revision;
        Map<String, ItemSnapshot> copy = new LinkedHashMap<String, ItemSnapshot>();
        if (items != null) {
            copy.putAll(items);
        }
        this.items = Collections.unmodifiableMap(copy);
    }

    public long revision() { return revision; }
    public Map<String, ItemSnapshot> items() { return items; }

    public ItemSnapshot item(String id) {
        return items.get(id);
    }

    public static Builder builder(long revision) {
        return new Builder(revision);
    }

    public static final class Builder {
        private final long revision;
        private final Map<String, ItemSnapshot> items = new LinkedHashMap<String, ItemSnapshot>();

        private Builder(long revision) {
            this.revision = revision;
        }

        public Builder put(String id, Object value) {
            items.put(id, new ItemSnapshot(value, ItemStatus.APPLIED, ""));
            return this;
        }

        public Builder put(String id, Object value, ItemStatus status, String message) {
            items.put(id, new ItemSnapshot(value, status, message));
            return this;
        }

        public MenuState build() {
            return new MenuState(revision, items);
        }
    }
}
