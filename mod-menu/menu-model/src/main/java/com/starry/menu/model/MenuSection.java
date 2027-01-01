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

    /** 将功能项包装为单分组列表：供「游戏功能」连续平铺，避免 MenuContentBody 对 s > 0 分组的额外间距预留。 */
    public static List<MenuSection> single(String id, String title, List<MenuItem> items) {
        return Collections.singletonList(new MenuSection(id, title, items));
    }
}
