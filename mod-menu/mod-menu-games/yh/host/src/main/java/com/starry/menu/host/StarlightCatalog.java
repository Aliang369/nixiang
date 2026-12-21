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

/** 异环私有菜单清单：game_id=yh；严格 6 项游戏功能，默认全部关闭。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "yh", context.getString(R.string.yh_app_name),
                context.getString(R.string.yh_app_name),
                context.getString(R.string.yh_catalog_subtitle),
                context.getString(R.string.yh_catalog_version), tabs);
    }

    private static MenuItem slider(Context c, String id, int label, int desc, int max, String unit) {
        return MenuItem.builder(id, ItemType.SLIDER)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .range(1d, (double) max, 1d).unit(unit).decimals(0).defaultValue(1d)
                .risk(Risk.MEDIUM).build();
    }

    private static MenuItem toggle(Context c, String id, int label, int desc) {
        return MenuItem.builder(id, ItemType.TOGGLE)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .defaultValue(Boolean.FALSE).risk(Risk.MEDIUM).build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuSection combat = new MenuSection("combat", c.getString(R.string.yh_section_combat),
                Arrays.asList(
                        toggle(c, "combat.invincible", R.string.yh_invincible_label, R.string.yh_invincible_desc),
                        slider(c, "combat.damageMultiplier", R.string.yh_damage_label, R.string.yh_damage_desc, 100, "x"),
                        toggle(c, "movement.infiniteJump", R.string.yh_jump_label, R.string.yh_jump_desc),
                        slider(c, "movement.speed", R.string.yh_move_label, R.string.yh_move_desc, 5, "x"),
                        toggle(c, "skills.infinite", R.string.yh_skill_label, R.string.yh_skill_desc),
                        toggle(c, "combat.fullRange", R.string.yh_range_label, R.string.yh_range_desc)));
        return new MenuTab(MenuTabIds.GAMEPLAY, c.getString(R.string.tab_gameplay),
                "bolt", "violet", c.getString(R.string.kicker_gameplay),
                c.getString(R.string.tab_gameplay_desc), c.getString(R.string.tab_gameplay_subtitle),
                Collections.singletonList(combat));
    }

    private static MenuTab workshopTab(Context c) {
        return new MenuTab(MenuTabIds.WORKSHOP, c.getString(R.string.tab_workshop), "sparkle", "mint",
                c.getString(R.string.kicker_workshop), c.getString(R.string.tab_workshop_desc),
                c.getString(R.string.tab_workshop_subtitle), Collections.<MenuSection>emptyList());
    }

    private static MenuTab accountTab(Context c) {
        return new MenuTab(MenuTabIds.ACCOUNT, c.getString(R.string.tab_account), "user", "gold",
                c.getString(R.string.kicker_account), c.getString(R.string.tab_account_desc),
                c.getString(R.string.tab_account_subtitle), Collections.<MenuSection>emptyList());
    }

    private static MenuTab preferencesTab(Context c) {
        return new MenuTab(MenuTabIds.PREFERENCES, c.getString(R.string.tab_preferences), "sliders", "cyan",
                c.getString(R.string.kicker_preferences), c.getString(R.string.tab_preferences_desc),
                c.getString(R.string.tab_preferences_subtitle), Collections.<MenuSection>emptyList());
    }

    private static MenuTab termsTab(Context c) {
        return new MenuTab(MenuTabIds.TERMS, c.getString(R.string.tab_terms), "shield", "pink",
                c.getString(R.string.kicker_terms), c.getString(R.string.tab_terms_desc),
                c.getString(R.string.tab_terms_subtitle), Collections.<MenuSection>emptyList());
    }
}
