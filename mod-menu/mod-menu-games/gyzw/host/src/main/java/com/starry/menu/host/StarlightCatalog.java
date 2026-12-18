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

/** 光阴之外私有菜单清单：game_id=gyzw，四项功能。 */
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
        return new MenuManifest(1, "gyzw", context.getString(R.string.gyzw_app_name),
                context.getString(R.string.gyzw_app_name),
                context.getString(R.string.gyzw_catalog_subtitle),
                context.getString(R.string.gyzw_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.gyzw_section_gameplay), Arrays.asList(
                        MenuItem.builder("combat.damage100", ItemType.TOGGLE)
                                .actionId("gameplay.combat.damage100")
                                .label(c.getString(R.string.gyzw_damage100_label))
                                .description(c.getString(R.string.gyzw_damage100_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.godMode", ItemType.TOGGLE)
                                .actionId("gameplay.combat.godMode")
                                .label(c.getString(R.string.gyzw_god_mode_label))
                                .description(c.getString(R.string.gyzw_god_mode_desc))
                                .defaultValue(Boolean.FALSE)
                                .build(),
                        MenuItem.builder("combat.battleSpeed", ItemType.SLIDER)
                                .actionId("gameplay.combat.battleSpeed")
                                .label(c.getString(R.string.gyzw_battle_speed_label))
                                .description(c.getString(R.string.gyzw_battle_speed_desc))
                                .range(1d, 10d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .build(),
                        MenuItem.builder("ads.noAds", ItemType.TOGGLE)
                                .actionId("gameplay.ads.noAds")
                                .label(c.getString(R.string.gyzw_no_ads_label))
                                .description(c.getString(R.string.gyzw_no_ads_desc))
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
