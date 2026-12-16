package com.starry.menu.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class MenuTab {
    private final String id;
    private final String label;
    private final String iconKey;
    private final String accentKey;
    private final String kicker;
    private final String desc;
    private final String subtitle;
    private final List<MenuSection> sections;

    public MenuTab(String id, String label, String iconKey, String accentKey, String kicker,
                   String desc, String subtitle, List<MenuSection> sections) {
        this.id = id;
        this.label = label;
        this.iconKey = iconKey;
        this.accentKey = accentKey;
        this.kicker = kicker;
        this.desc = desc;
        this.subtitle = subtitle;
        this.sections = Collections.unmodifiableList(new ArrayList<MenuSection>(sections));
    }

    public String id() { return id; }
    public String label() { return label; }
    public String iconKey() { return iconKey; }
    public String accentKey() { return accentKey; }
    public String kicker() { return kicker; }
    public String desc() { return desc; }
    public String subtitle() { return subtitle; }
    public List<MenuSection> sections() { return sections; }
}
