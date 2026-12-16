package com.starry.menu.model;

import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Pure-Java state holder shared by the controller and the verification entry. */
public final class MenuStateMachine {
    private final MenuManifest manifest;
    private final Map<String, ItemSnapshot> snapshots = new LinkedHashMap<String, ItemSnapshot>();
    private final Set<String> inFlight = new HashSet<String>();
    private final Map<String, Object> pendingValues = new HashMap<String, Object>();
    private long revision;

    public MenuStateMachine(MenuManifest manifest, MenuState initialState) {
        this.manifest = manifest;
        this.revision = 0L;
        if (initialState != null) {
            applyState(initialState);
        }
    }

    public MenuManifest manifest() { return manifest; }
    public long revision() { return revision; }

    public boolean isAvailable(MenuItem item, List<String> capabilities) {
        List<String> requires = item.requires();
        for (int i = 0; i < requires.size(); i++) {
            if (capabilities == null || !capabilities.contains(requires.get(i))) {
                return false;
            }
        }
        return true;
    }

    public boolean isInFlight(String itemId) {
        return inFlight.contains(itemId);
    }

    public boolean begin(MenuItem item, List<String> capabilities) {
        if (item == null || !item.isInteractive()) return false;
        if (inFlight.contains(item.id())) return false;
        if (!isAvailable(item, capabilities)) return false;
        inFlight.add(item.id());
        return true;
    }

    public void cancel(String itemId) {
        inFlight.remove(itemId);
        pendingValues.remove(itemId);
    }

    public void previewSlider(MenuItem item, Object rawValue) {
        if (!inFlight.contains(item.id())) return;
        pendingValues.put(item.id(), clampSlider(item, rawValue));
    }

    public Object valueOf(MenuItem item) {
        if (item == null) return null;
        if (pendingValues.containsKey(item.id())) {
            return pendingValues.get(item.id());
        }
        ItemSnapshot snapshot = snapshots.get(item.id());
        if (snapshot != null && snapshot.value() != null) {
            return snapshot.value();
        }
        return item.defaultValue();
    }

    public ItemStatus statusOf(String itemId) {
        ItemSnapshot snapshot = snapshots.get(itemId);
        return snapshot == null ? ItemStatus.IDLE : snapshot.status();
    }

    public String messageOf(String itemId) {
        ItemSnapshot snapshot = snapshots.get(itemId);
        return snapshot == null ? "" : snapshot.message();
    }

    public MenuState snapshot() {
        return new MenuState(revision, new LinkedHashMap<String, ItemSnapshot>(snapshots));
    }

    public boolean applyState(MenuState state) {
        if (state == null) return false;
        if (state.revision() < revision) return false;
        revision = state.revision();
        snapshots.clear();
        snapshots.putAll(state.items());
        return true;
    }

    public ActionResult applyResult(MenuItem item, Object submittedValue, ActionResult result) {
        if (item == null) return result;
        inFlight.remove(item.id());
        pendingValues.remove(item.id());
        if (result == null) {
            markError(item.id(), valueOf(item), ErrorCode.INTERNAL.name());
            return ActionResult.failure(ErrorCode.INTERNAL, "");
        }
        if (result.ok()) {
            if (result.state() != null) {
                applyState(result.state());
                if (!snapshots.containsKey(item.id())) {
                    snapshots.put(item.id(), new ItemSnapshot(submittedValue, ItemStatus.APPLIED, result.message()));
                }
            } else {
                snapshots.put(item.id(), new ItemSnapshot(submittedValue, ItemStatus.APPLIED, result.message()));
            }
            return result;
        }
        InvokeError error = result.error();
        String code = error == null ? ErrorCode.INTERNAL.name() : error.code().name();
        String message = error == null ? "" : error.message();
        markError(item.id(), valueOf(item), message);
        return ActionResult.failure(error == null ? ErrorCode.INTERNAL : error.code(), message);
    }

    private void markError(String itemId, Object value, String message) {
        snapshots.put(itemId, new ItemSnapshot(value, ItemStatus.ERROR, message));
    }

    public static double clampSlider(MenuItem item, Object raw) {
        double min = item.min();
        double max = item.max();
        double step = item.step() > 0 ? item.step() : 1d;
        double value;
        if (raw instanceof Number) {
            value = ((Number) raw).doubleValue();
        } else {
            try {
                value = Double.parseDouble(String.valueOf(raw));
            } catch (RuntimeException e) {
                value = min;
            }
        }
        if (Double.isNaN(value) || Double.isInfinite(value)) value = min;
        value = Math.min(max, Math.max(min, value));
        double steps = Math.round((value - min) / step);
        value = min + steps * step;
        value = Math.min(max, Math.max(min, value));
        return Math.round(value * 1000d) / 1000d;
    }

    public static String formatSlider(MenuItem item, Object value) {
        double v = value instanceof Number ? ((Number) value).doubleValue() : item.min();
        int decimals = item.decimals();
        String number;
        if (decimals <= 0) {
            number = String.valueOf(Math.round(v));
        } else {
            number = String.format(java.util.Locale.US, "%." + decimals + "f", v);
        }
        return number + item.unit();
    }

    /** Returns an error message, or null when the value is valid. */
    public static String validateInput(MenuItem item, String raw) {
        String value = raw == null ? "" : raw.trim();
        if (value.isEmpty()) return "EMPTY";
        if (value.length() > item.maxLength()) return "TOO_LONG";
        return null;
    }
}
