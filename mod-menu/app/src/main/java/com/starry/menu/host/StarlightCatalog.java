package com.starry.menu.host;

import android.content.Context;

import com.starry.menu.model.ActionTone;
import com.starry.menu.model.ConfirmSpec;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuSection;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.model.Risk;

import java.util.Arrays;
import java.util.List;

/** Built-in formal menu catalog. Swap this class to change the game without touching the UI. */
public final class StarlightCatalog {
    private StarlightCatalog() {
    }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context),
                accountTab(context),
                preferencesTab(context),
                termsTab(context));
        return new MenuManifest(1, "starlight.host", context.getString(R.string.app_name),
                context.getString(R.string.app_name),
                context.getString(R.string.catalog_subtitle),
                context.getString(R.string.catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Arrays.asList(
                new MenuSection("quick", c.getString(R.string.section_quick), Arrays.asList(
                        MenuItem.builder("quick.recommended", ItemType.ACTION)
                                .actionId("gameplay.quick.applyRecommended")
                                .iconKey("spark")
                                .label(c.getString(R.string.quick_recommended_label))
                                .description(c.getString(R.string.quick_recommended_desc))
                                .buttonLabel(c.getString(R.string.quick_recommended_button))
                                .tone(ActionTone.PRIMARY)
                                .build(),
                        MenuItem.builder("quick.turnOff", ItemType.ACTION)
                                .actionId("gameplay.quick.turnOffAll")
                                .iconKey("power")
                                .label(c.getString(R.string.quick_turn_off_label))
                                .description(c.getString(R.string.quick_turn_off_desc))
                                .buttonLabel(c.getString(R.string.quick_turn_off_button))
                                .tone(ActionTone.GHOST)
                                .confirm(new ConfirmSpec(
                                        c.getString(R.string.quick_turn_off_confirm_title),
                                        c.getString(R.string.quick_turn_off_confirm_text),
                                        c.getString(R.string.quick_turn_off_confirm_button),
                                        false))
                                .build())),
                new MenuSection("combat", c.getString(R.string.section_combat), Arrays.asList(
                        MenuItem.builder("combat.oneHit", ItemType.TOGGLE)
                                .actionId("gameplay.combat.oneHit")
                                .iconKey("target")
                                .label(c.getString(R.string.combat_one_hit_label))
                                .description(c.getString(R.string.combat_one_hit_desc))
                                .defaultValue(Boolean.TRUE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.godMode", ItemType.TOGGLE)
                                .actionId("gameplay.combat.godMode")
                                .iconKey("shield")
                                .label(c.getString(R.string.combat_god_mode_label))
                                .description(c.getString(R.string.combat_god_mode_desc))
                                .defaultValue(Boolean.FALSE)
                                .build(),
                        MenuItem.builder("combat.freezeTimer", ItemType.TOGGLE)
                                .actionId("gameplay.combat.freezeTimer")
                                .iconKey("hourglass")
                                .label(c.getString(R.string.combat_freeze_timer_label))
                                .description(c.getString(R.string.combat_freeze_timer_desc))
                                .defaultValue(Boolean.FALSE)
                                .build())),
                new MenuSection("values", c.getString(R.string.section_values), Arrays.asList(
                        MenuItem.builder("combat.damage", ItemType.SLIDER)
                                .actionId("gameplay.combat.damage")
                                .iconKey("flame")
                                .label(c.getString(R.string.combat_damage_label))
                                .description(c.getString(R.string.combat_damage_desc))
                                .range(1d, 100d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(25d)
                                .build())),
                new MenuSection("resources", c.getString(R.string.section_resources), Arrays.asList(
                        MenuItem.builder("resources.infiniteCoins", ItemType.TOGGLE)
                                .actionId("gameplay.resources.infiniteCoins")
                                .iconKey("coins")
                                .label(c.getString(R.string.resources_infinite_coins_label))
                                .description(c.getString(R.string.resources_infinite_coins_desc))
                                .defaultValue(Boolean.TRUE)
                                .build(),
                        MenuItem.builder("resources.autoCollect", ItemType.TOGGLE)
                                .actionId("gameplay.resources.autoCollect")
                                .iconKey("magnet")
                                .label(c.getString(R.string.resources_auto_collect_label))
                                .description(c.getString(R.string.resources_auto_collect_desc))
                                .defaultValue(Boolean.FALSE)
                                .build())),
                new MenuSection("strategy", c.getString(R.string.section_strategy), Arrays.asList(
                        MenuItem.builder("resources.syncTiming", ItemType.CHOICE)
                                .actionId("gameplay.resources.syncTiming")
                                .iconKey("timer")
                                .label(c.getString(R.string.resources_sync_timing_label))
                                .description(c.getString(R.string.resources_sync_timing_desc))
                                .option("immediate", c.getString(R.string.sync_timing_immediate))
                                .option("nextWave", c.getString(R.string.sync_timing_next_wave))
                                .option("restart", c.getString(R.string.sync_timing_restart))
                                .defaultValue("immediate")
                                .build())),
                new MenuSection("connection", c.getString(R.string.section_connection), Arrays.asList(
                        MenuItem.builder("resources.cloudSync", ItemType.TOGGLE)
                                .actionId("gameplay.resources.cloudSync")
                                .iconKey("cloud")
                                .label(c.getString(R.string.resources_cloud_sync_label))
                                .description(c.getString(R.string.resources_cloud_sync_desc))
                                .badge(c.getString(R.string.resources_cloud_sync_badge))
                                .requires("cloud.sync")
                                .unavailableReason(c.getString(R.string.resources_cloud_sync_unavailable))
                                .defaultValue(Boolean.FALSE)
                                .build())));
        return new MenuTab(MenuTabIds.GAMEPLAY,
                c.getString(R.string.tab_gameplay),
                "bolt", "violet",
                c.getString(R.string.kicker_gameplay),
                c.getString(R.string.tab_gameplay_desc),
                c.getString(R.string.tab_gameplay_subtitle),
                sections);
    }

    private static MenuTab accountTab(Context c) {
        List<MenuSection> sections = Arrays.asList(
                new MenuSection("profile", c.getString(R.string.account_profile_label), Arrays.asList(
                        MenuItem.builder("account.profile", ItemType.NOTE)
                                .iconKey("user")
                                .label(c.getString(R.string.account_profile_label))
                                .description(c.getString(R.string.account_profile_desc))
                                .badge(c.getString(R.string.account_profile_badge))
                                .build(),
                        MenuItem.builder("account.uid", ItemType.NOTE)
                                .iconKey("tag")
                                .label(c.getString(R.string.account_uid_label))
                                .description(c.getString(R.string.account_uid_desc))
                                .badge(c.getString(R.string.account_uid_badge))
                                .build(),
                        MenuItem.builder("account.membership", ItemType.NOTE)
                                .iconKey("crown")
                                .label(c.getString(R.string.account_membership_label))
                                .description(c.getString(R.string.account_membership_desc))
                                .badge(c.getString(R.string.account_membership_badge))
                                .build(),
                        MenuItem.builder("account.expiry", ItemType.NOTE)
                                .iconKey("clock")
                                .label(c.getString(R.string.account_expiry_label))
                                .description(c.getString(R.string.account_expiry_desc))
                                .badge(c.getString(R.string.account_expiry_badge))
                                .build())),
                new MenuSection("accountActions", c.getString(R.string.tab_account_desc), Arrays.asList(
                        MenuItem.builder("account.refresh", ItemType.ACTION)
                                .actionId("account.refreshConnection")
                                .iconKey("refresh")
                                .label(c.getString(R.string.account_refresh_label))
                                .description(c.getString(R.string.account_refresh_desc))
                                .buttonLabel(c.getString(R.string.account_refresh_button))
                                .tone(ActionTone.PRIMARY)
                                .build(),
                        MenuItem.builder("account.bindDevice", ItemType.ACTION)
                                .actionId("account.bindDevice")
                                .iconKey("link")
                                .label(c.getString(R.string.account_bind_label))
                                .description(c.getString(R.string.account_bind_desc))
                                .buttonLabel(c.getString(R.string.account_bind_button))
                                .tone(ActionTone.GHOST)
                                .requires("account.login")
                                .unavailableReason(c.getString(R.string.account_bind_desc))
                                .build(),
                        MenuItem.builder("account.unbindDevice", ItemType.ACTION)
                                .actionId("account.unbindDevice")
                                .iconKey("device")
                                .label(c.getString(R.string.account_unbind_label))
                                .description(c.getString(R.string.account_unbind_desc))
                                .buttonLabel(c.getString(R.string.account_unbind_button))
                                .tone(ActionTone.GHOST)
                                .requires("account.login")
                                .unavailableReason(c.getString(R.string.account_unbind_desc))
                                .build(),
                        MenuItem.builder("account.logout", ItemType.ACTION)
                                .actionId("account.logout")
                                .iconKey("logout")
                                .label(c.getString(R.string.account_logout_label))
                                .description(c.getString(R.string.account_logout_desc))
                                .buttonLabel(c.getString(R.string.account_logout_button))
                                .tone(ActionTone.GHOST)
                                .requires("account.login")
                                .unavailableReason(c.getString(R.string.account_logout_desc))
                                .build())),
                new MenuSection("accountConnection", c.getString(R.string.account_connection_label), Arrays.asList(
                        MenuItem.builder("account.connection", ItemType.NOTE)
                                .iconKey("info")
                                .label(c.getString(R.string.account_connection_label))
                                .description(c.getString(R.string.account_connection_desc))
                                .badge(c.getString(R.string.account_connection_badge))
                                .build())));
        return new MenuTab(MenuTabIds.ACCOUNT,
                c.getString(R.string.tab_account),
                "user", "gold",
                c.getString(R.string.kicker_account),
                c.getString(R.string.tab_account_desc),
                c.getString(R.string.tab_account_subtitle),
                sections);
    }

    private static MenuTab preferencesTab(Context c) {
        List<MenuSection> sections = Arrays.asList(
                new MenuSection("appearance", c.getString(R.string.tab_preferences_desc), Arrays.asList(
                        MenuItem.builder("prefs.glass", ItemType.CHOICE)
                                .actionId("prefs.glass")
                                .iconKey("palette")
                                .label(c.getString(R.string.prefs_glass_label))
                                .description(c.getString(R.string.prefs_glass_desc))
                                .option("clear", c.getString(R.string.glass_clear))
                                .option("standard", c.getString(R.string.glass_standard))
                                .option("rich", c.getString(R.string.glass_rich))
                                .defaultValue("standard")
                                .build(),
                        MenuItem.builder("prefs.reduceMotion", ItemType.TOGGLE)
                                .actionId("prefs.reduceMotion")
                                .iconKey("wind")
                                .label(c.getString(R.string.prefs_reduce_motion_label))
                                .description(c.getString(R.string.prefs_reduce_motion_desc))
                                .defaultValue(Boolean.FALSE)
                                .build())),
                new MenuSection("localProfile", c.getString(R.string.prefs_profile_name_label), Arrays.asList(
                        MenuItem.builder("prefs.profileName", ItemType.INPUT)
                                .iconKey("tag")
                                .label(c.getString(R.string.prefs_profile_name_label))
                                .description(c.getString(R.string.prefs_profile_name_desc))
                                .defaultValue(c.getString(R.string.prefs_profile_name_default))
                                .placeholder(c.getString(R.string.prefs_profile_name_placeholder))
                                .maxLength(20)
                                .build(),
                        MenuItem.builder("prefs.applyProfileName", ItemType.ACTION)
                                .actionId("prefs.applyProfileName")
                                .iconKey("check")
                                .label(c.getString(R.string.prefs_apply_name_label))
                                .description(c.getString(R.string.prefs_apply_name_desc))
                                .buttonLabel(c.getString(R.string.prefs_apply_name_button))
                                .tone(ActionTone.PRIMARY)
                                .inputItemId("prefs.profileName")
                                .build())),
                new MenuSection("reset", c.getString(R.string.prefs_reset_label), Arrays.asList(
                        MenuItem.builder("prefs.resetAll", ItemType.ACTION)
                                .actionId("prefs.resetAll")
                                .iconKey("refresh")
                                .label(c.getString(R.string.prefs_reset_label))
                                .description(c.getString(R.string.prefs_reset_desc))
                                .buttonLabel(c.getString(R.string.prefs_reset_button))
                                .tone(ActionTone.DANGER)
                                .confirm(new ConfirmSpec(
                                        c.getString(R.string.prefs_reset_confirm_title),
                                        c.getString(R.string.prefs_reset_confirm_text),
                                        c.getString(R.string.prefs_reset_confirm_button),
                                        true))
                                .build())));
        return new MenuTab(MenuTabIds.PREFERENCES,
                c.getString(R.string.tab_preferences),
                "sliders", "cyan",
                c.getString(R.string.kicker_preferences),
                c.getString(R.string.tab_preferences_desc),
                c.getString(R.string.tab_preferences_subtitle),
                sections);
    }

    private static MenuTab termsTab(Context c) {
        List<MenuSection> sections = Arrays.asList(
                new MenuSection("termsDocs", c.getString(R.string.section_terms_docs), Arrays.asList(
                        MenuItem.builder("terms.scope", ItemType.NOTE)
                                .iconKey("book")
                                .label(c.getString(R.string.terms_scope_label))
                                .description(c.getString(R.string.terms_scope_desc))
                                .badge(c.getString(R.string.terms_scope_badge))
                                .build(),
                        MenuItem.builder("terms.disclaimer", ItemType.NOTE)
                                .iconKey("alert")
                                .label(c.getString(R.string.terms_disclaimer_label))
                                .description(c.getString(R.string.terms_disclaimer_desc))
                                .badge(c.getString(R.string.terms_disclaimer_badge))
                                .build(),
                        MenuItem.builder("terms.data", ItemType.NOTE)
                                .iconKey("shield")
                                .label(c.getString(R.string.terms_data_label))
                                .description(c.getString(R.string.terms_data_desc))
                                .badge(c.getString(R.string.terms_data_badge))
                                .build(),
                        MenuItem.builder("terms.safety", ItemType.NOTE)
                                .iconKey("lock")
                                .label(c.getString(R.string.terms_safety_label))
                                .description(c.getString(R.string.terms_safety_desc))
                                .badge(c.getString(R.string.terms_safety_badge))
                                .build(),
                        MenuItem.builder("terms.service", ItemType.NOTE)
                                .iconKey("info")
                                .label(c.getString(R.string.terms_service_label))
                                .description(c.getString(R.string.terms_service_desc))
                                .badge(c.getString(R.string.terms_service_badge))
                                .build())));
        return new MenuTab(MenuTabIds.TERMS,
                c.getString(R.string.tab_terms),
                "book", "pink",
                c.getString(R.string.kicker_terms),
                c.getString(R.string.tab_terms_desc),
                c.getString(R.string.tab_terms_subtitle),
                sections);
    }
}
