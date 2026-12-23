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

/** 白银之城 1.0.0.0 星光版私有菜单清单：game_id=byzc；只列 5 项点名单功能。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "byzc", context.getString(R.string.byzc_app_name),
                context.getString(R.string.byzc_app_name),
                context.getString(R.string.byzc_catalog_subtitle),
                context.getString(R.string.byzc_catalog_version), tabs);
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

    private static MenuItem slider(Context c, String id, String actionId, int label, int desc,
                                   double min, double max, double step, double defaultValue) {
        return MenuItem.builder(id, ItemType.SLIDER)
                .actionId(actionId)
                .label(c.getString(label))
                .description(c.getString(desc))
                .range(min, max, step)
                .unit("x")
                .decimals(0)
                .defaultValue(defaultValue)
                .risk(Risk.MEDIUM)
                .build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuItem damage = slider(c, "combat.damageRate", "gameplay.combat.damageRate",
                R.string.byzc_damage_label, R.string.byzc_damage_desc, 1d, 100d, 1d, 1d);
        MenuItem invincible = toggle(c, "combat.invincible", "gameplay.combat.invincible",
                R.string.byzc_invincible_label, R.string.byzc_invincible_desc);
        MenuItem skill = toggle(c, "combat.infiniteSkill", "gameplay.combat.infiniteSkill",
                R.string.byzc_skill_label, R.string.byzc_skill_desc);
        MenuItem speed = slider(c, "movement.speed", "gameplay.movement.speed",
                R.string.byzc_speed_label, R.string.byzc_speed_desc, 1d, 5d, 1d, 1d);
        MenuItem jump = toggle(c, "movement.infiniteJump", "gameplay.movement.infiniteJump",
                R.string.byzc_jump_label, R.string.byzc_jump_desc);
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.byzc_section_gameplay),
                        Arrays.asList(invincible, damage, skill, speed, jump)));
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
