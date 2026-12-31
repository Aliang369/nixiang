package com.starry.menu.host;

import android.content.Context;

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

/** 蔚蓝档案 3.0.2 私有菜单清单：game_id=wlda，仅点名五项功能，模板 5 tab 原样保留。 */
public final class StarlightCatalog {
    private StarlightCatalog() {
    }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context),
                workshopTab(context),
                accountTab(context),
                preferencesTab(context),
                termsTab(context));
        return new MenuManifest(1, "wlda", context.getString(R.string.wlda_app_name),
                context.getString(R.string.wlda_app_name),
                context.getString(R.string.wlda_catalog_subtitle),
                context.getString(R.string.wlda_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.wlda_section_gameplay), Arrays.asList(
                        MenuItem.builder("gameplay.dmgMul", ItemType.SLIDER)
                                .actionId("gameplay.dmgMul")
                                .label(c.getString(R.string.wlda_dmg_label))
                                .description(c.getString(R.string.wlda_dmg_desc))
                                .range(1d, 100d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.aspdMul", ItemType.SLIDER)
                                .actionId("gameplay.aspdMul")
                                .label(c.getString(R.string.wlda_aspd_label))
                                .description(c.getString(R.string.wlda_aspd_desc))
                                .range(1d, 100d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.godMode", ItemType.TOGGLE)
                                .actionId("gameplay.godMode")
                                .label(c.getString(R.string.wlda_god_label))
                                .description(c.getString(R.string.wlda_god_desc))
                                .defaultValue(false)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.moveMul", ItemType.SLIDER)
                                .actionId("gameplay.moveMul")
                                .label(c.getString(R.string.wlda_move_label))
                                .description(c.getString(R.string.wlda_move_desc))
                                .range(1d, 5d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.skillInf", ItemType.TOGGLE)
                                .actionId("gameplay.skillInf")
                                .label(c.getString(R.string.wlda_skill_label))
                                .description(c.getString(R.string.wlda_skill_desc))
                                .defaultValue(false)
                                .risk(Risk.MEDIUM)
                                .build())));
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
