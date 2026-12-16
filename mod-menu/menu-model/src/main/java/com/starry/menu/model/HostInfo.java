package com.starry.menu.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class HostInfo {
    private final String kind;
    private final List<String> capabilities;

    public HostInfo(String kind, List<String> capabilities) {
        this.kind = kind == null ? "" : kind;
        this.capabilities = Collections.unmodifiableList(new ArrayList<String>(capabilities));
    }

    public String kind() { return kind; }
    public List<String> capabilities() { return capabilities; }

    public boolean has(String capability) {
        return capabilities.contains(capability);
    }
}
