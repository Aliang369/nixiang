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

/** 元气骑士 8.9.0 私有菜单清单：game_id=yqqs，六项功能（与 8.8.1 文档口径一致）。 */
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
        return new MenuManifest(1, "yqqs", context.getString(R.string.yqqs_app_name),
                context.getString(R.string.yqqs_app_name),
                context.getString(R.string.yqqs_catalog_subtitle),
                context.getString(R.string.yqqs_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.yqqs_section_gameplay), Arrays.asList(
                        MenuItem.builder("resource.infinite", ItemType.TOGGLE)
                                .actionId("resource.infinite")
                                .label(c.getString(R.string.yqqs_res_label))
                                .description(c.getString(R.string.yqqs_res_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.damageMultiplier", ItemType.SLIDER)
                                .actionId("combat.damageMultiplier")
                                .label(c.getString(R.string.yqqs_dmg_label))
                                .description(c.getString(R.string.yqqs_dmg_desc))
                                .range(1d, 100d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.invincible", ItemType.TOGGLE)
                                .actionId("combat.invincible")
                                .label(c.getString(R.string.yqqs_inv_label))
                                .description(c.getString(R.string.yqqs_inv_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("skill.infinite", ItemType.TOGGLE)
                                .actionId("skill.infinite")
                                .label(c.getString(R.string.yqqs_skill_label))
                                .description(c.getString(R.string.yqqs_skill_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("movement.speedMultiplier", ItemType.SLIDER)
                                .actionId("movement.speedMultiplier")
                                .label(c.getString(R.string.yqqs_mspeed_label))
                                .description(c.getString(R.string.yqqs_mspeed_desc))
                                .range(1d, 3d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.fireRateMultiplier", ItemType.SLIDER)
                                .actionId("combat.fireRateMultiplier")
                                .label(c.getString(R.string.yqqs_fspeed_label))
                                .description(c.getString(R.string.yqqs_fspeed_desc))
                                .range(1d, 10d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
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
