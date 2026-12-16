package com.starry.menu.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class MenuSection {
    private final String id;
    private final String title;
    private final List<MenuItem> items;

    public MenuSection(String id, String title, List<MenuItem> items) {
        this.id = id;
        this.title = title;
        this.items = Collections.unmodifiableList(new ArrayList<MenuItem>(items));
    }

    public String id() { return id; }
    public String title() { return title; }
    public List<MenuItem> items() { return items; }
}
