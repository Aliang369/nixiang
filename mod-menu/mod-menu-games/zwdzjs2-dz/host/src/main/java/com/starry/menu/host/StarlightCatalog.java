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

/** 植物大战僵尸2（定制）私有菜单清单：game_id=zwdzjs2dz，6 项功能。 */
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
        return new MenuManifest(1, "zwdzjs2dz", context.getString(R.string.zwdzjs2dz_app_name),
                context.getString(R.string.zwdzjs2dz_app_name),
                context.getString(R.string.zwdzjs2dz_catalog_subtitle),
                context.getString(R.string.zwdzjs2dz_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.zwdzjs2dz_section_gameplay), Arrays.asList(
                        MenuItem.builder("gameplay.infiniteSun", ItemType.TOGGLE)
                                .actionId("gameplay.infiniteSun")
                                .label(c.getString(R.string.zwdzjs2dz_infinite_sun_label))
                                .description(c.getString(R.string.zwdzjs2dz_infinite_sun_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.noCooldown", ItemType.TOGGLE)
                                .actionId("gameplay.noCooldown")
                                .label(c.getString(R.string.zwdzjs2dz_no_cd_label))
                                .description(c.getString(R.string.zwdzjs2dz_no_cd_desc))
                                .defaultValue(Boolean.FALSE)
                                .build(),
                        MenuItem.builder("gameplay.autoCollect", ItemType.TOGGLE)
                                .actionId("gameplay.autoCollect")
                                .label(c.getString(R.string.zwdzjs2dz_auto_collect_label))
                                .description(c.getString(R.string.zwdzjs2dz_auto_collect_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.plantInvincible", ItemType.TOGGLE)
                                .actionId("gameplay.plantInvincible")
                                .label(c.getString(R.string.zwdzjs2dz_plant_invincible_label))
                                .description(c.getString(R.string.zwdzjs2dz_plant_invincible_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.overlapPlant", ItemType.TOGGLE)
                                .actionId("gameplay.overlapPlant")
                                .label(c.getString(R.string.zwdzjs2dz_overlap_plant_label))
                                .description(c.getString(R.string.zwdzjs2dz_overlap_plant_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("gameplay.battleSpeed", ItemType.SLIDER)
                                .actionId("gameplay.battleSpeed")
                                .label(c.getString(R.string.zwdzjs2dz_battle_speed_label))
                                .description(c.getString(R.string.zwdzjs2dz_battle_speed_desc))
                                .range(1, 10, 1)
                                .defaultValue(1)
                                .decimals(0)
                                .unit("x")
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
