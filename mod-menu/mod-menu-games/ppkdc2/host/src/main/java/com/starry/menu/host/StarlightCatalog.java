package com.starry.menu.host;

import android.content.Context;

import com.starry.menu.model.ActionTone;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuSection;
import com.starry.menu.model.MenuTab;
import com.starry.menu.model.MenuTabIds;
import com.starry.menu.model.Risk;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** 跑跑卡丁车 1.48.2 定制2 私有菜单清单：game_id=ppkdc2。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context),
                workshopTab(context),
                accountTab(context),
                preferencesTab(context),
                termsTab(context));
        return new MenuManifest(1, "ppkdc2", context.getString(R.string.ppkdc2_app_name),
                context.getString(R.string.ppkdc2_app_name),
                context.getString(R.string.ppkdc2_catalog_subtitle),
                context.getString(R.string.ppkdc2_catalog_version),
                tabs);
    }

    private static MenuItem input(Context c, String id, int label, int desc) {
        return MenuItem.builder(id, ItemType.INPUT)
                .label(c.getString(label))
                .description(c.getString(desc))
                .defaultValue("1.00")
                .maxLength(5)
                .placeholder("1.00")
                .risk(Risk.LOW)
                .build();
    }

    private static MenuItem apply(Context c, String id, String actionId, String target, int label, int desc) {
        return MenuItem.builder(id, ItemType.ACTION)
                .actionId(actionId)
                .label(c.getString(label))
                .description(c.getString(desc))
                .buttonLabel(c.getString(R.string.ppkdc2_apply_button))
                .tone(ActionTone.PRIMARY)
                .inputItemId(target)
                .risk(Risk.LOW)
                .build();
    }

    private static MenuItem extendInput(Context c, String id, int label, int desc) {
        return MenuItem.builder(id, ItemType.INPUT)
                .label(c.getString(label))
                .description(c.getString(desc))
                .defaultValue("0.00")
                .maxLength(5)
                .placeholder("0.00")
                .risk(Risk.LOW)
                .build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuItem shortcutsToggle = MenuItem.builder("workshop.shortcuts", ItemType.TOGGLE)
                .actionId("gameplay.workshop.shortcuts")
                .label(c.getString(R.string.ppkdc2_shortcuts_toggle_label))
                .description(c.getString(R.string.ppkdc2_shortcuts_toggle_desc))
                .defaultValue(Boolean.FALSE)
                .risk(Risk.LOW)
                .build();
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("speed", c.getString(R.string.ppkdc2_section_gameplay), Arrays.asList(
                        input(c, "speed.normal.input", R.string.ppkdc2_normal_label, R.string.ppkdc2_normal_desc),
                        apply(c, "speed.normal.apply", "gameplay.custom.apply.speed.normal", "speed.normal.input",
                                R.string.ppkdc2_apply_normal_label, R.string.ppkdc2_apply_normal_desc),
                        input(c, "speed.nitro.input", R.string.ppkdc2_nitro_label, R.string.ppkdc2_nitro_desc),
                        apply(c, "speed.nitro.apply", "gameplay.custom.apply.speed.nitro", "speed.nitro.input",
                                R.string.ppkdc2_apply_nitro_label, R.string.ppkdc2_apply_nitro_desc),
                        extendInput(c, "nitro.extend.input", R.string.ppkdc2_extend_label, R.string.ppkdc2_extend_desc),
                        apply(c, "nitro.extend.apply", "gameplay.custom.apply.nitro.extend", "nitro.extend.input",
                                R.string.ppkdc2_apply_extend_label, R.string.ppkdc2_apply_extend_desc),
                        shortcutsToggle)));
        return new MenuTab(MenuTabIds.GAMEPLAY,
                c.getString(R.string.tab_gameplay),
                "bolt", "violet",
                c.getString(R.string.kicker_gameplay),
                c.getString(R.string.tab_gameplay_desc),
                c.getString(R.string.tab_gameplay_subtitle),
                sections);
    }

    private static MenuTab workshopTab(Context c) {
        return new MenuTab(MenuTabIds.WORKSHOP,
                c.getString(R.string.tab_workshop),
                "sparkle", "mint",
                c.getString(R.string.kicker_workshop),
                c.getString(R.string.tab_workshop_desc),
                c.getString(R.string.tab_workshop_subtitle),
                Collections.<MenuSection>emptyList());
    }

    private static MenuTab accountTab(Context c) {
        return new MenuTab(MenuTabIds.ACCOUNT,
                c.getString(R.string.tab_account),
                "user", "gold",
                c.getString(R.string.kicker_account),
                c.getString(R.string.tab_account_desc),
                c.getString(R.string.tab_account_subtitle),
                Collections.<MenuSection>emptyList());
    }

    private static MenuTab preferencesTab(Context c) {
        return new MenuTab(MenuTabIds.PREFERENCES,
                c.getString(R.string.tab_preferences),
                "sliders", "cyan",
                c.getString(R.string.kicker_preferences),
                c.getString(R.string.tab_preferences_desc),
                c.getString(R.string.tab_preferences_subtitle),
                Collections.<MenuSection>emptyList());
    }

    private static MenuTab termsTab(Context c) {
        return new MenuTab(MenuTabIds.TERMS,
                c.getString(R.string.tab_terms),
                "shield", "pink",
                c.getString(R.string.kicker_terms),
                c.getString(R.string.tab_terms_desc),
                c.getString(R.string.tab_terms_subtitle),
                Collections.<MenuSection>emptyList());
    }
}
