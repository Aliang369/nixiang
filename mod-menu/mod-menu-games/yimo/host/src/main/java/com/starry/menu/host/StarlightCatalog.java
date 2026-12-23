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

/** 伊莫私有菜单清单：game_id=ym，沿用历史六项功能语义。 */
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
        return new MenuManifest(1, "ym", context.getString(R.string.yimo_app_name),
                context.getString(R.string.yimo_app_name),
                context.getString(R.string.yimo_catalog_subtitle),
                context.getString(R.string.yimo_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.yimo_section_gameplay), Arrays.asList(
                        MenuItem.builder("combat.petExecute", ItemType.TOGGLE)
                                .actionId("gameplay.combat.petExecute")
                                .label(c.getString(R.string.yimo_execute_label))
                                .description(c.getString(R.string.yimo_execute_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.HIGH)
                                .build(),
                        MenuItem.builder("movement.speed", ItemType.SLIDER)
                                .actionId("gameplay.movement.speed")
                                .label(c.getString(R.string.yimo_speed_label))
                                .description(c.getString(R.string.yimo_speed_desc))
                                .range(1d, 10d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .build(),
                        MenuItem.builder("player.invincible", ItemType.TOGGLE)
                                .actionId("gameplay.player.invincible")
                                .label(c.getString(R.string.yimo_invincible_label))
                                .description(c.getString(R.string.yimo_invincible_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("movement.infiniteJump", ItemType.TOGGLE)
                                .actionId("gameplay.movement.infiniteJump")
                                .label(c.getString(R.string.yimo_jump_label))
                                .description(c.getString(R.string.yimo_jump_desc))
                                .defaultValue(Boolean.FALSE)
                                .build(),
                        MenuItem.builder("player.infiniteStamina", ItemType.TOGGLE)
                                .actionId("gameplay.player.infiniteStamina")
                                .label(c.getString(R.string.yimo_stamina_label))
                                .description(c.getString(R.string.yimo_stamina_desc))
                                .defaultValue(Boolean.FALSE)
                                .build(),
                        MenuItem.builder("movement.teleportCollect", ItemType.TOGGLE)
                                .actionId("gameplay.movement.teleportCollect")
                                .label(c.getString(R.string.yimo_teleport_label))
                                .description(c.getString(R.string.yimo_teleport_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.HIGH)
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
