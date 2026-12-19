package com.starry.menu.model.verify;

import com.starry.menu.model.AccountAccess;
import com.starry.menu.model.AccountRules;
import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.ActionTone;
import com.starry.menu.model.Announcement;
import com.starry.menu.model.Capabilities;
import com.starry.menu.model.ConfirmSpec;
import com.starry.menu.model.ErrorCode;
import com.starry.menu.model.FeatureRule;
import com.starry.menu.model.FeatureUnlockResult;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuManifestSnapshot;
import com.starry.menu.model.MenuSection;
import com.starry.menu.model.NativeMenuEntitlement;
import com.starry.menu.model.MenuState;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.Risk;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

public final class ModelVerifier {
    private static int checks;

    public static void main(String[] args) {
        verifyManifest();
        verifyDropdown();
        verifySliderMath();
        verifyStateMachine();
        verifyAccountRules();
        verifyAccountSnapshot();
        verifyNativeMenuSnapshot();
        verifyAnnouncement();
        System.out.println("MODEL_VERIFY_OK checks=" + checks);
    }

    private static void verifyManifest() {
        MenuManifest manifest = referenceManifest();
        List<String> errors = manifest.validate();
        check(errors.isEmpty(), "reference manifest validates: " + errors);
        check(manifest.findItem("t.flag") != null, "findItem resolves id");
        check(manifest.allItems().size() == 7, "allItems counts every item");

        MenuItem dup = MenuItem.builder("t.flag", ItemType.TOGGLE).actionId("a.flag")
                .label("dup").defaultValue(Boolean.TRUE).build();
        MenuManifest broken = new MenuManifest(1, "g", "g", "m", "", "",
                Collections.singletonList(new MenuTab("tab", "tab", "bolt", "violet", "K", "", "",
                        Collections.singletonList(new MenuSection("s", "s", Arrays.asList(
                                manifest.findItem("t.flag"), dup))))));
        List<String> brokenErrors = broken.validate();
        check(!brokenErrors.isEmpty(), "duplicate id/actionId is reported");
    }

    private static void verifySliderMath() {
        MenuItem slider = referenceManifest().findItem("t.slider");
        check(MenuStateMachine.clampSlider(slider, 0) == 1d, "clamp below min");
        check(MenuStateMachine.clampSlider(slider, 1000) == 100d, "clamp above max");
        check(MenuStateMachine.clampSlider(slider, 12.6) == 13d, "round to step");
        check(MenuStateMachine.clampSlider(slider, "bad") == 1d, "invalid numeric falls to min");
        check("13x".equals(MenuStateMachine.formatSlider(slider, 13d)), "format slider unit");
        check("EMPTY".equals(MenuStateMachine.validateInput(referenceManifest().findItem("t.input"), "  ")), "empty input rejected");
        check(MenuStateMachine.validateInput(referenceManifest().findItem("t.input"), "ok") == null, "valid input accepted");
    }

    private static void verifyStateMachine() {
        MenuManifest manifest = referenceManifest();
        MenuState initial = MenuState.builder(1).put("t.flag", Boolean.FALSE).build();
        MenuStateMachine machine = new MenuStateMachine(manifest, initial);
        List<String> capabilities = Arrays.asList(Capabilities.STATE_READ, Capabilities.ACTION_INVOKE);
        MenuItem flag = manifest.findItem("t.flag");
        MenuItem locked = manifest.findItem("t.locked");

        check(!machine.isAvailable(locked, capabilities), "missing capability is unavailable");
        check(machine.begin(flag, capabilities), "first begin accepted");
        check(!machine.begin(flag, capabilities), "duplicate begin ignored");
        check(!machine.begin(locked, capabilities), "unavailable item cannot begin");

        machine.previewSlider(manifest.findItem("t.slider"), 50);
        check(machine.valueOf(flag) == Boolean.FALSE, "toggle keeps authoritative value while busy");

        MenuState next = MenuState.builder(2).put("t.flag", Boolean.TRUE).build();
        ActionResult ok = machine.applyResult(flag, Boolean.TRUE, ActionResult.success(next, "ok"));
        check(ok.ok(), "success result applied");
        check(machine.revision() == 2, "revision advances");
        check(Boolean.TRUE.equals(machine.valueOf(flag)), "authoritative value merged");
        check(!machine.isInFlight("t.flag"), "in-flight cleared");

        MenuState stale = MenuState.builder(1).put("t.flag", Boolean.FALSE).build();
        check(!machine.applyState(stale), "stale revision ignored");
        check(Boolean.TRUE.equals(machine.valueOf(flag)), "stale state does not overwrite");

        machine.begin(flag, capabilities);
        ActionResult failed = machine.applyResult(flag, Boolean.FALSE,
                ActionResult.failure(ErrorCode.UNAVAILABLE, "unavailable"));
        check(!failed.ok(), "failure result preserved");
        check(machine.statusOf("t.flag") == ItemStatus.ERROR, "failure marks error status");
        check(Boolean.TRUE.equals(machine.valueOf(flag)), "failed value keeps last authoritative value");
        check(machine.begin(flag, capabilities), "retry allowed after failure");
        machine.cancel("t.flag");
        check(!machine.isInFlight("t.flag"), "cancel clears in-flight");

        machine.begin(manifest.findItem("t.slider"), capabilities);
        machine.previewSlider(manifest.findItem("t.slider"), 50);
        check(Double.valueOf(50d).equals(machine.valueOf(manifest.findItem("t.slider"))), "slider preview shown while busy");
        machine.applyResult(manifest.findItem("t.slider"), 50d, ActionResult.success(
                MenuState.builder(3).put("t.slider", 50d).build(), "ok"));
        check(Double.valueOf(50d).equals(machine.valueOf(manifest.findItem("t.slider"))), "slider value merged after result");
    }

    private static void verifyAccountRules() {
        check(AccountRules.validateUsername("星光玩家") == null, "valid username accepted");
        check(AccountRules.USERNAME_LENGTH.equals(AccountRules.validateUsername("a")), "short username rejected");
        check(AccountRules.USERNAME_CHARS.equals(AccountRules.validateUsername("a<b")), "angle bracket rejected");
        check(AccountRules.USERNAME_EMAIL.equals(AccountRules.validateUsername("12345@qq.com")), "email as username rejected");
        check(AccountRules.USERNAME_PHONE.equals(AccountRules.validateUsername("13800138000")), "phone as username rejected");
        check(AccountRules.validateNewPassword("star7player", "Star2026+") == null, "complex password accepted");
        check(AccountRules.validateNewPassword("a123456", "al99999.") == null, "6+ char password with any characters accepted");
        check(AccountRules.validateNewPassword("star7player", "abcdef") == null, "simple 6-char password accepted like WP community");
        check(AccountRules.validateNewPassword("star7player", "abc12345") == null, "common password accepted like WP community");
        check(AccountRules.validateNewPassword("star2026", "star2026") == null, "same-as-username password accepted like WP community");
        check(AccountRules.validateNewPassword("star7player", "abcde") != null, "password shorter than 6 rejected");
        check(AccountRules.PASSWORD_LENGTH.equals(AccountRules.validateNewPassword("star7player", "Ab1+")), "short password rejected");
        StringBuilder max = new StringBuilder();
        for (int i = 0; i < 128; i++) max.append('a');
        check(AccountRules.validateNewPassword("star7player", max.toString()) == null, "128-char password accepted");
        check(AccountRules.PASSWORD_LENGTH.equals(AccountRules.validateNewPassword("star7player", max + "a")), "overlong password rejected");
        check(AccountRules.CONFIRM_MISMATCH.equals(AccountRules.validateConfirm("Star2026+", "Star2027+")), "mismatched confirm rejected");
        check(AccountRules.validateConfirm("Star2026+", "Star2026+") == null, "matched confirm accepted");
        check(AccountRules.validateEmail("123456@qq.com") == null, "qq email accepted");
        check(AccountRules.EMAIL_QQ_ONLY.equals(AccountRules.validateEmail("123456@163.com")), "non-qq email rejected");
        check(AccountRules.validateCode("123456") == null, "six digit code accepted");
        check(AccountRules.CODE_FORMAT.equals(AccountRules.validateCode("12345")), "short code rejected");
        check(AccountRules.ACCOUNT_EMPTY.equals(AccountRules.validateAccount("  ")), "empty account rejected");
    }

    private static void verifyAccountSnapshot() {
        AccountSnapshot snapshot = new AccountSnapshot(true, "42", "star", "星光", "star@qq.com",
                "https://img.example/a.png", 55, 2, "钻石会员", "2027-01-01");
        check(snapshot.loggedIn() && "42".equals(snapshot.userId()), "account snapshot keeps user id");
        check("star".equals(snapshot.username()) && "星光".equals(snapshot.nickname()), "account snapshot keeps names");
        check("star@qq.com".equals(snapshot.email()) && snapshot.points() == 55, "account snapshot keeps email and points");
        check("https://img.example/a.png".equals(snapshot.avatarUrl()), "account snapshot keeps avatar url");
        check(snapshot.vipLevel() == 2 && "钻石会员".equals(snapshot.vipName()), "account snapshot keeps vip level and name");
        check("2027-01-01".equals(snapshot.vipExpDate()), "account snapshot keeps vip expiry");
    }


    private static void verifyNativeMenuSnapshot() {
        MenuManifest manifest = referenceManifest();
        String json = MenuManifestSnapshot.toJson(manifest);
        check(json.contains("\"gameId\":\"verify.game\""), "snapshot has gameId");
        check(json.contains("\"schemaVersion\":1"), "snapshot has schemaVersion");
        check(json.contains("\"id\":\"t.flag\""), "snapshot has item id");
        check(json.contains("\"defaultValue\":false"), "snapshot carries toggle default");
        check(json.contains("\"confirm\":{\"title\":\"sure\""), "snapshot carries confirm spec");
        check(json.contains("\"requires\":[\"cloud.sync\"]"), "snapshot carries requires");
        check(json.equals(MenuManifestSnapshot.toJson(manifest)), "snapshot is deterministic");
        check(MenuManifestSnapshot.sha256Hex(json).length() == 64, "snapshot sha256 hex length");
        MenuManifest other = new MenuManifest(1, "verify.game", "Verify 2", "Menu", "sub", "1.0", manifest.tabs());
        check(!json.equals(MenuManifestSnapshot.toJson(other)), "snapshot changes with manifest content");

        NativeMenuEntitlement none = NativeMenuEntitlement.none();
        check(!none.isApproved() && !none.allows("t.flag"), "unknown entitlement allows nothing");
        Set<String> allowed = new HashSet<String>();
        allowed.add("t.flag");
        NativeMenuEntitlement approved = new NativeMenuEntitlement("fp", "approved", "1.0", allowed);
        check(approved.isApproved() && approved.allows("t.flag"), "approved entitlement allows listed id");
        check(!approved.allows("t.slider"), "approved entitlement denies unlisted id");
        NativeMenuEntitlement pending = new NativeMenuEntitlement("fp", "pending", "", allowed);
        check(!pending.allows("t.flag"), "non-approved entitlement never allows");
        check(approved.policyAllows("t.flag") && !approved.policyAllows("t.slider"),
                "policy allowance reflects backend feature checkboxes");
        check(!pending.policyAllows("t.flag"), "pending version has no policy allowance");
        NativeMenuEntitlement stopped = new NativeMenuEntitlement("fp", "approved", "1.0", allowed, false);
        check(!stopped.isGameEnabled() && !stopped.allows("t.flag"), "stopped game allows nothing");
        check(!approved.isAccountLoginMode() && NativeMenuEntitlement.AUTH_MODE_OPEN.equals(approved.authMode()),
                "default entitlement is open login mode");
        NativeMenuEntitlement accountMode = new NativeMenuEntitlement("fp", "approved", "1.0", allowed, true, "account");
        check(accountMode.isAccountLoginMode() && "account".equals(accountMode.authMode()),
                "account login mode exposed from entitlement");
        check(accountMode.allows("t.flag"), "account mode keeps allowed list; login gate is separate");
        NativeMenuEntitlement cardMode = new NativeMenuEntitlement("fp", "approved", "1.0", allowed, true, "card");
        check(!cardMode.isAccountLoginMode(), "card mode is not a native menu login mode");

        FeatureRule vipRule = FeatureRule.vip(1, "超级会员");
        check(vipRule.isVip() && vipRule.vipLevel() == 1 && "超级会员".equals(vipRule.vipName()),
                "vip feature rule keeps level and name");
        FeatureRule dayRule = FeatureRule.points(100, "day");
        check(dayRule.isPoints() && dayRule.pointsCost() == 100 && !dayRule.isPermanent(),
                "points rule day mode parsed");
        FeatureRule permRule = FeatureRule.points(200, "permanent");
        check(permRule.isPoints() && permRule.isPermanent(), "points rule permanent mode parsed");
        FeatureRule customRule = FeatureRule.custom();
        check(customRule.isCustom() && !customRule.isFree(), "custom rule parsed");
        FeatureRule unknownRule = new FeatureRule("card", 0, "", 0, "");
        check(unknownRule.isFree(), "unknown rule type falls back to free");
        Map<String, FeatureRule> ruleMap = new HashMap<String, FeatureRule>();
        ruleMap.put("t.flag", vipRule);
        ruleMap.put("t.slider", dayRule);
        ruleMap.put("t.note", customRule);
        NativeMenuEntitlement ruled = new NativeMenuEntitlement("fp", "approved", "1.0", allowed,
                true, "account", ruleMap);
        check(ruled.featureRule("t.flag").isVip(), "entitlement exposes vip rule");
        check(ruled.featureRule("t.slider").isPoints() && ruled.featureRule("t.slider").pointsCost() == 100,
                "entitlement exposes points rule");
        check(ruled.featureRule("t.action").isFree(), "missing rule defaults to free");
        check(ruled.allows("t.flag"), "feature rules do not weaken backend allowed list");
        Map<String, Boolean> granted = new HashMap<String, Boolean>();
        granted.put("t.flag", Boolean.TRUE);
        granted.put("t.slider", Boolean.FALSE);
        AccountAccess access = AccountAccess.of(80, 1, "超级会员", granted, null);
        check(access.isValid() && access.points() == 80 && access.vipLevel() == 1, "account access snapshot fields");
        check(access.isGranted("t.flag") && !access.isGranted("t.slider") && !access.isGranted("t.action"),
                "account access only grants matched keys");
        check(!AccountAccess.none().isValid() && !AccountAccess.none().isGranted("t.flag"),
                "empty account access grants nothing");
        FeatureUnlockResult unlockOk = FeatureUnlockResult.success("ok", 30, false);
        check(unlockOk.ok() && unlockOk.points() == 30 && "ok".equals(unlockOk.message()),
                "unlock result carries success payload");
        check(!FeatureUnlockResult.failure("no").ok(), "unlock failure flagged");
    }

    private static void verifyAnnouncement() {
        Announcement a = new Announcement(7, "维护通知", "今晚维护", Announcement.POPUP_ONCE_DEVICE, -3);
        check(a.id() == 7 && "维护通知".equals(a.title()) && "今晚维护".equals(a.content()),
                "announcement carries id/title/content");
        check(a.onceDevice(), "once_device popup mode parsed");
        check(a.countdownSeconds() == 0, "negative countdown clamps to 0");
        Announcement b = new Announcement(8, "", "正文", "unknown", 5);
        check(!b.onceDevice() && Announcement.POPUP_EVERY_OPEN.equals(b.popupMode()),
                "unknown popup mode falls back to every_open");
        check(b.countdownSeconds() == 5, "positive countdown retained");
        check("".equals(b.title()) && "正文".equals(b.content()), "null/empty fields normalized");
        Announcement c = new Announcement(9, null, null, null, 0);
        check("".equals(c.title()) && "".equals(c.content()) && !c.onceDevice(),
                "null announcement fields normalized");
    }

    private static void verifyDropdown() {
        List<MenuItem> items = new ArrayList<MenuItem>();
        items.add(MenuItem.builder("t.dropdown", ItemType.DROPDOWN)
                .label("dropdown").option("0", "A").option("1", "B").option("2", "C")
                .defaultValue("0").maxLength(64).build());
        items.add(MenuItem.builder("t.dropApply", ItemType.ACTION).actionId("a.dropApply")
                .label("apply").buttonLabel("apply").inputItemId("t.dropdown").build());
        MenuManifest ok = new MenuManifest(1, "verify.game", "Verify", "Menu", "sub", "1.0",
                Collections.singletonList(new MenuTab("gameplay", "Gameplay", "bolt", "violet", "K", "d", "s",
                        Collections.singletonList(new MenuSection("main", "Main", items)))));
        check(ok.validate().isEmpty(), "dropdown manifest validates: " + ok.validate());
        check(ok.findItem("t.dropdown").type() == ItemType.DROPDOWN, "dropdown type kept");
        check(ok.findItem("t.dropdown").options().size() == 3, "dropdown options kept");
        String json = MenuManifestSnapshot.toJson(ok);
        check(json.contains("\"type\":\"DROPDOWN\""), "dropdown snapshot type");
        check(json.contains("\"inputItemId\":\"t.dropdown\""), "dropdown bound action snapshot");
        List<MenuItem> badItems = new ArrayList<MenuItem>();
        badItems.add(MenuItem.builder("t.dropdown", ItemType.DROPDOWN)
                .label("dropdown").option("0", "A").option("1", "B").defaultValue("9").build());
        MenuManifest bad = new MenuManifest(1, "verify.game", "Verify", "Menu", "sub", "1.0",
                Collections.singletonList(new MenuTab("gameplay", "Gameplay", "bolt", "violet", "K", "d", "s",
                        Collections.singletonList(new MenuSection("main", "Main", badItems)))));
        check(!bad.validate().isEmpty(), "dropdown default outside options rejected");
    }

    private static MenuManifest referenceManifest() {
        List<MenuItem> items = new ArrayList<MenuItem>();
        items.add(MenuItem.builder("t.flag", ItemType.TOGGLE).actionId("a.flag")
                .label("flag").description("desc").defaultValue(Boolean.FALSE).build());
        items.add(MenuItem.builder("t.slider", ItemType.SLIDER).actionId("a.slider")
                .label("slider").range(1, 100, 1).unit("x").defaultValue(25d).decimals(0).build());
        items.add(MenuItem.builder("t.choice", ItemType.CHOICE).actionId("a.choice")
                .label("choice").option("a", "A").option("b", "B").defaultValue("a").build());
        items.add(MenuItem.builder("t.input", ItemType.INPUT).actionId("a.input")
                .label("input").maxLength(8).defaultValue("").build());
        items.add(MenuItem.builder("t.action", ItemType.ACTION).actionId("a.action")
                .label("action").buttonLabel("go").tone(ActionTone.PRIMARY)
                .confirm(new ConfirmSpec("sure", "text", "yes", true)).risk(Risk.MEDIUM).build());
        items.add(MenuItem.builder("t.locked", ItemType.TOGGLE).actionId("a.locked")
                .label("locked").requires("cloud.sync").unavailableReason("not connected")
                .defaultValue(Boolean.FALSE).build());
        items.add(MenuItem.builder("t.note", ItemType.NOTE).label("note").badge("info").build());
        return new MenuManifest(1, "verify.game", "Verify", "Menu", "sub", "1.0",
                Collections.singletonList(new MenuTab("gameplay", "Gameplay", "bolt", "violet", "K", "d", "s",
                        Collections.singletonList(new MenuSection("main", "Main", items)))));
    }

    private static void check(boolean condition, String message) {
        checks++;
        if (!condition) {
            throw new AssertionError("check failed: " + message);
        }
    }
}
