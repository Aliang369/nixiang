package com.starry.menu.model;

import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.Map;
import java.util.Set;

/** 客户端按清单版本拿到的原生菜单放行结果（只做界面/调用门控，不是安全边界）。 */
public final class NativeMenuEntitlement {
    public static final String STATUS_UNKNOWN = "unknown";
    public static final String STATUS_PENDING = "pending";
    public static final String STATUS_APPROVED = "approved";
    public static final String STATUS_REJECTED = "rejected";
    public static final String STATUS_RETIRED = "retired";
    /** 登录模式两态（新菜单无卡密）：off=免登录（默认）/ account=账号登录。 */
    public static final String AUTH_MODE_OPEN = "off";
    public static final String AUTH_MODE_ACCOUNT = "account";

    private final String fingerprint;
    private final String status;
    private final String versionLabel;
    private final Set<String> allowed;
    private final boolean gameEnabled;
    private final String authMode;
    private final Map<String, FeatureRule> rules;
    /** 后台原始放行名单（不随停止游戏清空），用于区分「功能被后台关闭」与其它不可用原因。 */
    private final Set<String> declaredAllowed;

    public NativeMenuEntitlement(String fingerprint, String status, String versionLabel,
                                 Set<String> allowed) {
        this(fingerprint, status, versionLabel, allowed, true);
    }

    public NativeMenuEntitlement(String fingerprint, String status, String versionLabel,
                                 Set<String> allowed, boolean gameEnabled) {
        this(fingerprint, status, versionLabel, allowed, gameEnabled, AUTH_MODE_OPEN);
    }

    public NativeMenuEntitlement(String fingerprint, String status, String versionLabel,
                                 Set<String> allowed, boolean gameEnabled, String authMode) {
        this(fingerprint, status, versionLabel, allowed, gameEnabled, authMode, null);
    }

    public NativeMenuEntitlement(String fingerprint, String status, String versionLabel,
                                 Set<String> allowed, boolean gameEnabled, String authMode,
                                 Map<String, FeatureRule> rules) {
        this.fingerprint = fingerprint == null ? "" : fingerprint;
        this.status = status == null || status.isEmpty() ? STATUS_UNKNOWN : status;
        this.versionLabel = versionLabel == null ? "" : versionLabel;
        this.gameEnabled = gameEnabled;
        this.authMode = authMode != null && AUTH_MODE_ACCOUNT.equalsIgnoreCase(authMode.trim())
                ? AUTH_MODE_ACCOUNT : AUTH_MODE_OPEN;
        Map<String, FeatureRule> ruleCopy = new LinkedHashMap<String, FeatureRule>();
        if (rules != null) {
            for (Map.Entry<String, FeatureRule> e : rules.entrySet()) {
                if (e.getKey() != null && !e.getKey().isEmpty() && e.getValue() != null
                        && !e.getValue().isFree()) {
                    ruleCopy.put(e.getKey(), e.getValue());
                }
            }
        }
        this.rules = Collections.unmodifiableMap(ruleCopy);
        Set<String> declared = new LinkedHashSet<String>();
        if (allowed != null) {
            for (String id : allowed) {
                if (id != null && !id.isEmpty()) declared.add(id);
            }
        }
        this.declaredAllowed = Collections.unmodifiableSet(declared);
        Set<String> copy = new LinkedHashSet<String>();
        if (STATUS_APPROVED.equals(this.status) && gameEnabled) {
            copy.addAll(declared);
        }
        this.allowed = Collections.unmodifiableSet(copy);
    }

    public static NativeMenuEntitlement none() {
        return new NativeMenuEntitlement("", STATUS_UNKNOWN, "", null);
    }

    public String fingerprint() { return fingerprint; }
    public String status() { return status; }
    public String versionLabel() { return versionLabel; }
    public Set<String> allowed() { return allowed; }
    public boolean isGameEnabled() { return gameEnabled; }
    public boolean isGameStopped() { return !gameEnabled; }
    public String authMode() { return authMode; }
    public boolean isAccountLoginMode() { return AUTH_MODE_ACCOUNT.equals(authMode); }

    /** 功能解锁规则（非免费项才有条目）；没有配置时返回 free。 */
    public FeatureRule featureRule(String itemId) {
        FeatureRule rule = itemId == null ? null : rules.get(itemId);
        return rule == null ? FeatureRule.free() : rule;
    }

    public Map<String, FeatureRule> featureRules() { return rules; }

    public boolean isApproved() { return STATUS_APPROVED.equals(status); }

    /** 已发布版本里该功能是否在后台放行名单中（不含停止游戏因素）；用于按后台勾选展示「禁止使用」。 */
    public boolean policyAllows(String itemId) {
        return STATUS_APPROVED.equals(status) && itemId != null && declaredAllowed.contains(itemId);
    }

    /** 只有审核通过且该功能在放行名单里才返回 true。 */
    public boolean allows(String itemId) {
        return isApproved() && gameEnabled && itemId != null && allowed.contains(itemId);
    }
}
