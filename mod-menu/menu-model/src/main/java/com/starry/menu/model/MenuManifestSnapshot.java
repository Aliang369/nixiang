package com.starry.menu.model;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;

/**
 * 把本地 MenuManifest 序列化成固定字段顺序的 JSON 快照，用于客户端上报与本地缓存键。
 * 服务端会再次规范化并按排序键序列化后计算内容指纹；这里的字符串只负责把清单内容完整、
 * 稳定地传给服务端（字段缺失/为 null 统一按空串）。
 */
public final class MenuManifestSnapshot {
    private static final char[] HEX = "0123456789abcdef".toCharArray();

    private MenuManifestSnapshot() {
    }

    public static String toJson(MenuManifest manifest) {
        StringBuilder sb = new StringBuilder(16384);
        sb.append('{');
        sb.append("\"schemaVersion\":").append(manifest.schemaVersion());
        sb.append(",\"gameId\":");
        writeString(sb, manifest.gameId());
        sb.append(",\"gameName\":");
        writeString(sb, manifest.gameName());
        sb.append(",\"title\":");
        writeString(sb, manifest.title());
        sb.append(",\"subtitle\":");
        writeString(sb, manifest.subtitle());
        sb.append(",\"versionLabel\":");
        writeString(sb, manifest.versionLabel());
        sb.append(",\"tabs\":[");
        for (int i = 0; i < manifest.tabs().size(); i++) {
            if (i > 0) sb.append(',');
            writeTab(sb, manifest.tabs().get(i));
        }
        sb.append("]}");
        return sb.toString();
    }

    private static void writeTab(StringBuilder sb, MenuTab tab) {
        sb.append("{\"id\":");
        writeString(sb, tab.id());
        sb.append(",\"label\":");
        writeString(sb, tab.label());
        sb.append(",\"iconKey\":");
        writeString(sb, tab.iconKey());
        sb.append(",\"accentKey\":");
        writeString(sb, tab.accentKey());
        sb.append(",\"kicker\":");
        writeString(sb, tab.kicker());
        sb.append(",\"desc\":");
        writeString(sb, tab.desc());
        sb.append(",\"subtitle\":");
        writeString(sb, tab.subtitle());
        sb.append(",\"sections\":[");
        for (int i = 0; i < tab.sections().size(); i++) {
            if (i > 0) sb.append(',');
            writeSection(sb, tab.sections().get(i));
        }
        sb.append("]}");
    }

    private static void writeSection(StringBuilder sb, MenuSection section) {
        sb.append("{\"id\":");
        writeString(sb, section.id());
        sb.append(",\"title\":");
        writeString(sb, section.title());
        sb.append(",\"items\":[");
        for (int i = 0; i < section.items().size(); i++) {
            if (i > 0) sb.append(',');
            writeItem(sb, section.items().get(i));
        }
        sb.append("]}");
    }

    private static void writeItem(StringBuilder sb, MenuItem item) {
        sb.append("{\"id\":");
        writeString(sb, item.id());
        sb.append(",\"type\":");
        writeString(sb, item.type() == null ? "" : item.type().name());
        sb.append(",\"actionId\":");
        writeString(sb, item.actionId());
        sb.append(",\"label\":");
        writeString(sb, item.label());
        sb.append(",\"description\":");
        writeString(sb, item.description());
        sb.append(",\"tag\":");
        writeString(sb, item.tag());
        sb.append(",\"badge\":");
        writeString(sb, item.badge());
        sb.append(",\"defaultValue\":");
        writeValue(sb, item.defaultValue());
        sb.append(",\"min\":");
        writeNumber(sb, item.min());
        sb.append(",\"max\":");
        writeNumber(sb, item.max());
        sb.append(",\"step\":");
        writeNumber(sb, item.step());
        sb.append(",\"unit\":");
        writeString(sb, item.unit());
        sb.append(",\"decimals\":").append(item.decimals());
        sb.append(",\"options\":[");
        for (int i = 0; i < item.options().size(); i++) {
            if (i > 0) sb.append(',');
            MenuOption option = item.options().get(i);
            sb.append("{\"value\":");
            writeString(sb, option.value());
            sb.append(",\"label\":");
            writeString(sb, option.label());
            sb.append('}');
        }
        sb.append("],\"maxLength\":").append(item.maxLength());
        sb.append(",\"placeholder\":");
        writeString(sb, item.placeholder());
        sb.append(",\"buttonLabel\":");
        writeString(sb, item.buttonLabel());
        sb.append(",\"inputItemId\":");
        writeString(sb, item.inputItemId());
        sb.append(",\"tone\":");
        writeString(sb, item.tone() == null ? "" : item.tone().name());
        sb.append(",\"confirm\":");
        if (item.confirm() == null) {
            sb.append("null");
        } else {
            ConfirmSpec confirm = item.confirm();
            sb.append("{\"title\":");
            writeString(sb, confirm.title());
            sb.append(",\"text\":");
            writeString(sb, confirm.text());
            sb.append(",\"confirmLabel\":");
            writeString(sb, confirm.confirmLabel());
            sb.append(",\"danger\":").append(confirm.danger()).append('}');
        }
        sb.append(",\"risk\":");
        writeString(sb, item.risk() == null ? "" : item.risk().name());
        sb.append(",\"requires\":");
        writeStringArray(sb, item.requires());
        sb.append(",\"unavailableReason\":");
        writeString(sb, item.unavailableReason());
        sb.append('}');
    }

    private static void writeStringArray(StringBuilder sb, java.util.List<String> values) {
        sb.append('[');
        if (values != null) {
            for (int i = 0; i < values.size(); i++) {
                if (i > 0) sb.append(',');
                writeString(sb, values.get(i));
            }
        }
        sb.append(']');
    }

    private static void writeValue(StringBuilder sb, Object value) {
        if (value == null) {
            sb.append("null");
        } else if (value instanceof Boolean) {
            sb.append(((Boolean) value).booleanValue() ? "true" : "false");
        } else if (value instanceof Number) {
            writeNumber(sb, ((Number) value).doubleValue());
        } else {
            writeString(sb, String.valueOf(value));
        }
    }

    private static void writeNumber(StringBuilder sb, double value) {
        if (Double.isNaN(value) || Double.isInfinite(value)) {
            sb.append("null");
            return;
        }
        sb.append(Double.toString(value));
    }

    private static void writeString(StringBuilder sb, String value) {
        String text = value == null ? "" : value;
        sb.append('"');
        for (int i = 0; i < text.length(); i++) {
            char c = text.charAt(i);
            switch (c) {
                case '"': sb.append("\\\""); break;
                case '\\': sb.append("\\\\"); break;
                case '\b': sb.append("\\b"); break;
                case '\f': sb.append("\\f"); break;
                case '\n': sb.append("\\n"); break;
                case '\r': sb.append("\\r"); break;
                case '\t': sb.append("\\t"); break;
                default:
                    if (c < 0x20) {
                        sb.append("\\u");
                        sb.append(HEX[(c >> 12) & 0xf]);
                        sb.append(HEX[(c >> 8) & 0xf]);
                        sb.append(HEX[(c >> 4) & 0xf]);
                        sb.append(HEX[c & 0xf]);
                    } else {
                        sb.append(c);
                    }
            }
        }
        sb.append('"');
    }

    /** 本地缓存键用：对快照字符串做 SHA-256（与服务端规范指纹不要求相同）。 */
    public static String sha256Hex(String text) {
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            byte[] hash = digest.digest((text == null ? "" : text).getBytes(StandardCharsets.UTF_8));
            StringBuilder out = new StringBuilder(hash.length * 2);
            for (int i = 0; i < hash.length; i++) {
                int v = hash[i] & 0xff;
                out.append(HEX[v >>> 4]).append(HEX[v & 0x0f]);
            }
            return out.toString();
        } catch (Exception e) {
            return "";
        }
    }
}
