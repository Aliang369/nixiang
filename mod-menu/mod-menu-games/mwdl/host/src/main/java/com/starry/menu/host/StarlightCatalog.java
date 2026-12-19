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

/** 迷雾大陆私有菜单清单：game_id=mwdl，复刻旧版七项功能。 */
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
        return new MenuManifest(1, "mwdl", context.getString(R.string.mwdl_app_name),
                context.getString(R.string.mwdl_app_name),
                context.getString(R.string.mwdl_catalog_subtitle),
                context.getString(R.string.mwdl_catalog_version),
                tabs);
    }

    private static MenuItem toggle(Context c, String id, String actionId, int label, int desc,
                                   Risk risk) {
        return MenuItem.builder(id, ItemType.TOGGLE)
                .actionId(actionId)
                .label(c.getString(label))
                .description(c.getString(desc))
                .defaultValue(Boolean.FALSE)
                .risk(risk)
                .build();
    }

    private static MenuItem slider(Context c, String id, String actionId, int label, int desc,
                                   double min, double max, double step, double def) {
        return MenuItem.builder(id, ItemType.SLIDER)
                .actionId(actionId)
                .label(c.getString(label))
                .description(c.getString(desc))
                .range(min, max, step)
                .unit("x")
                .decimals(0)
                .defaultValue(def)
                .risk(Risk.MEDIUM)
                .build();
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.mwdl_section_gameplay), Arrays.asList(
                        slider(c, "combat.damageRate", "gameplay.combat.damageRate",
                                R.string.mwdl_damage_label, R.string.mwdl_damage_desc,
                                1d, 1000d, 1d, 100d),
                        toggle(c, "combat.invincible", "gameplay.combat.invincible",
                                R.string.mwdl_invincible_label, R.string.mwdl_invincible_desc, Risk.MEDIUM),
                        slider(c, "combat.moveSpeed", "gameplay.combat.moveSpeed",
                                R.string.mwdl_speed_label, R.string.mwdl_speed_desc,
                                1d, 10d, 1d, 1d),
                        toggle(c, "combat.infiniteSkill", "gameplay.combat.infiniteSkill",
                                R.string.mwdl_infinite_label, R.string.mwdl_infinite_desc, Risk.MEDIUM),
                        toggle(c, "combat.autoFight", "gameplay.combat.autoFight",
                                R.string.mwdl_auto_label, R.string.mwdl_auto_desc, Risk.MEDIUM),
                        toggle(c, "combat.pickAll", "gameplay.combat.pickAll",
                                R.string.mwdl_pick_label, R.string.mwdl_pick_desc, Risk.LOW),
                        toggle(c, "combat.kill", "gameplay.combat.kill",
                                R.string.mwdl_kill_label, R.string.mwdl_kill_desc, Risk.HIGH))));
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
