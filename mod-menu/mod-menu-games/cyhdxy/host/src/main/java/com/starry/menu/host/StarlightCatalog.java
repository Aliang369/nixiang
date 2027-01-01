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

/** 苍翼：混沌效应 1.1.8 私有菜单清单：game_id=cyhdxy，八项点名功能（无限技能拆分为无限蓝与无限冷却）。 */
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
        return new MenuManifest(1, "cyhdxy", context.getString(R.string.cyhdxy_app_name),
                context.getString(R.string.cyhdxy_app_name),
                context.getString(R.string.cyhdxy_catalog_subtitle),
                context.getString(R.string.cyhdxy_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        // 单分组平铺（MenuSection.single），与模板「游戏功能」页规则一致
        List<MenuSection> sections = MenuSection.single(
                "gameplay", c.getString(R.string.cyhdxy_section_gameplay), Arrays.asList(
                        MenuItem.builder("combat.damageMultiplier", ItemType.SLIDER)
                                .actionId("combat.damageMultiplier")
                                .label(c.getString(R.string.cyhdxy_damage_label))
                                .description(c.getString(R.string.cyhdxy_damage_desc))
                                .range(1d, 100d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.invincible", ItemType.TOGGLE)
                                .actionId("combat.invincible")
                                .label(c.getString(R.string.cyhdxy_invincible_label))
                                .description(c.getString(R.string.cyhdxy_invincible_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("skill.infiniteMp", ItemType.TOGGLE)
                                .actionId("skill.infiniteMp")
                                .label(c.getString(R.string.cyhdxy_infinite_mp_label))
                                .description(c.getString(R.string.cyhdxy_infinite_mp_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("skill.infiniteCd", ItemType.TOGGLE)
                                .actionId("skill.infiniteCd")
                                .label(c.getString(R.string.cyhdxy_infinite_cd_label))
                                .description(c.getString(R.string.cyhdxy_infinite_cd_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.attackSpeed", ItemType.SLIDER)
                                .actionId("combat.attackSpeed")
                                .label(c.getString(R.string.cyhdxy_attack_speed_label))
                                .description(c.getString(R.string.cyhdxy_attack_speed_desc))
                                .range(1d, 10d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("movement.speedMultiplier", ItemType.SLIDER)
                                .actionId("movement.speedMultiplier")
                                .label(c.getString(R.string.cyhdxy_move_speed_label))
                                .description(c.getString(R.string.cyhdxy_move_speed_desc))
                                .range(1d, 5d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.fullScreenAttack", ItemType.TOGGLE)
                                .actionId("combat.fullScreenAttack")
                                .label(c.getString(R.string.cyhdxy_fullscreen_label))
                                .description(c.getString(R.string.cyhdxy_fullscreen_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("economy.infiniteDataPoint", ItemType.TOGGLE)
                                .actionId("economy.infiniteDataPoint")
                                .label(c.getString(R.string.cyhdxy_datapoint_label))
                                .description(c.getString(R.string.cyhdxy_datapoint_desc))
                                .defaultValue(Boolean.FALSE)
                                .risk(Risk.MEDIUM)
                                .build()));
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
