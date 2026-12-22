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

/** 月圆之夜 1.6.30.5 星光版私有菜单清单：game_id=yyzy；只列 3 项点名单功能。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "yyzy", context.getString(R.string.yyzy_app_name),
                context.getString(R.string.yyzy_app_name),
                context.getString(R.string.yyzy_catalog_subtitle),
                context.getString(R.string.yyzy_catalog_version), tabs);
    }

    private static MenuItem toggle(Context c, String id, String actionId, int label, int desc) {
        return MenuItem.builder(id, ItemType.TOGGLE)
                .actionId(actionId)
                .label(c.getString(label))
                .description(c.getString(desc))
                .defaultValue(Boolean.FALSE)
                .risk(Risk.MEDIUM)
                .build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuItem damage = MenuItem.builder("combat.damageRate", ItemType.SLIDER)
                .actionId("gameplay.combat.damageRate")
                .label(c.getString(R.string.yyzy_damage_label))
                .description(c.getString(R.string.yyzy_damage_desc))
                .range(1d, 100d, 1d)
                .unit("x")
                .decimals(0)
                .defaultValue(100d)
                .risk(Risk.MEDIUM)
                .build();
        MenuItem invincible = toggle(c, "combat.invincible", "gameplay.combat.invincible",
                R.string.yyzy_invincible_label, R.string.yyzy_invincible_desc);
        MenuItem coins = toggle(c, "economy.infiniteCoins", "gameplay.economy.infiniteCoins",
                R.string.yyzy_coins_label, R.string.yyzy_coins_desc);
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.yyzy_section_gameplay),
                        Arrays.asList(damage, invincible, coins)));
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
