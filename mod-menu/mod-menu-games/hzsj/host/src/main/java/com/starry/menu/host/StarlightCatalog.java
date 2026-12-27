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

/** 魂坠深境私有菜单清单：game_id=hzsj，沿用旧菜单六项功能语义（不增不减）。 */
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
        return new MenuManifest(1, "hzsj", context.getString(R.string.hzsj_app_name),
                context.getString(R.string.hzsj_app_name),
                context.getString(R.string.hzsj_catalog_subtitle),
                context.getString(R.string.hzsj_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.hzsj_section_gameplay), Arrays.asList(
                        MenuItem.builder("combat.seckill", ItemType.TOGGLE)
                                .actionId("gameplay.combat.seckill")
                                .label(c.getString(R.string.hzsj_seckill_label))
                                .description(c.getString(R.string.hzsj_seckill_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.HIGH)
                                .build(),
                        MenuItem.builder("combat.invincible", ItemType.TOGGLE)
                                .actionId("gameplay.combat.invincible")
                                .label(c.getString(R.string.hzsj_invincible_label))
                                .description(c.getString(R.string.hzsj_invincible_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.HIGH)
                                .build(),
                        MenuItem.builder("cards.infinite", ItemType.TOGGLE)
                                .actionId("gameplay.cards.infinite")
                                .label(c.getString(R.string.hzsj_infcard_label))
                                .description(c.getString(R.string.hzsj_infcard_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("economy.infiniteCoin", ItemType.TOGGLE)
                                .actionId("gameplay.economy.infiniteCoin")
                                .label(c.getString(R.string.hzsj_infcoin_label))
                                .description(c.getString(R.string.hzsj_infcoin_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("economy.infiniteCrystal", ItemType.TOGGLE)
                                .actionId("gameplay.economy.infiniteCrystal")
                                .label(c.getString(R.string.hzsj_infcrystal_label))
                                .description(c.getString(R.string.hzsj_infcrystal_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.autoWin", ItemType.TOGGLE)
                                .actionId("gameplay.combat.autoWin")
                                .label(c.getString(R.string.hzsj_autowin_label))
                                .description(c.getString(R.string.hzsj_autowin_desc))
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
