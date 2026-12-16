package com.starry.menu.model.verify;

import com.starry.menu.model.AccountSnapshot;
import com.starry.menu.model.ActionResult;
import com.starry.menu.model.ActionTone;
import com.starry.menu.model.Capabilities;
import com.starry.menu.model.ConfirmSpec;
import com.starry.menu.model.ConnectionState;
import com.starry.menu.model.ErrorCode;
import com.starry.menu.model.HostInfo;
import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuAction;
import com.starry.menu.model.MenuHost;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuSection;
import com.starry.menu.model.MenuState;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.Risk;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

public final class ModelVerifier {
    private static int checks;

    public static void main(String[] args) {
        verifyManifest();
        verifySliderMath();
        verifyStateMachine();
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

    private static MenuManifest referenceManifest() {
        List<MenuItem> items = new ArrayList<MenuItem>();
        items.add(MenuItem.builder("t.flag", ItemType.TOGGLE).actionId("a.flag")
                .label("flag").description("desc").iconKey("bolt").defaultValue(Boolean.FALSE).build());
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
