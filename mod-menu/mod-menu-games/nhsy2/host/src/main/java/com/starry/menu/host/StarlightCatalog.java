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

/** 霓虹深渊2私有菜单清单：game_id=nhsy2；战斗 6 项、资源 6 项，共 12 项。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "nhsy2", context.getString(R.string.nhsy2_app_name),
                context.getString(R.string.nhsy2_app_name),
                context.getString(R.string.nhsy2_catalog_subtitle),
                context.getString(R.string.nhsy2_catalog_version), tabs);
    }

    private static MenuItem slider(Context c, String id, int label, int desc, int max) {
        return MenuItem.builder(id, ItemType.SLIDER)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .range(1d, (double) max, 1d).unit("x").decimals(0).defaultValue(1d)
                .risk(Risk.MEDIUM).build();
    }

    private static MenuItem toggle(Context c, String id, int label, int desc) {
        return MenuItem.builder(id, ItemType.TOGGLE)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .defaultValue(Boolean.FALSE).risk(Risk.MEDIUM).build();
    }

    private static MenuItem action(Context c, String id, int label, int desc, int button) {
        return MenuItem.builder(id, ItemType.ACTION)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .buttonLabel(c.getString(button)).tone(ActionTone.PRIMARY)
                .risk(Risk.MEDIUM).build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuSection combat = new MenuSection("combat", c.getString(R.string.nhsy2_section_combat),
                Arrays.asList(
                        slider(c, "combat.damageMultiplier", R.string.nhsy2_damage_label, R.string.nhsy2_damage_desc, 100),
                        toggle(c, "combat.invincible", R.string.nhsy2_invincible_label, R.string.nhsy2_invincible_desc),
                        toggle(c, "combat.fullscreenAttack", R.string.nhsy2_fullscreen_label, R.string.nhsy2_fullscreen_desc),
                        slider(c, "movement.speedMultiplier", R.string.nhsy2_speed_label, R.string.nhsy2_speed_desc, 10),
                        toggle(c, "movement.infiniteJump", R.string.nhsy2_jump_label, R.string.nhsy2_jump_desc),
                        action(c, "weapon.upgrade", R.string.nhsy2_weapon_label, R.string.nhsy2_weapon_desc, R.string.nhsy2_weapon_action)));
        MenuSection resources = new MenuSection("resources", c.getString(R.string.nhsy2_section_resources),
                Arrays.asList(
                        toggle(c, "unlock.standardEdition", R.string.nhsy2_standard_label, R.string.nhsy2_standard_desc),
                        toggle(c, "economy.infiniteBombs", R.string.nhsy2_bomb_label, R.string.nhsy2_bomb_desc),
                        toggle(c, "economy.infiniteCoins", R.string.nhsy2_coin_label, R.string.nhsy2_coin_desc),
                        toggle(c, "economy.infiniteCrystals", R.string.nhsy2_crystal_label, R.string.nhsy2_crystal_desc),
                        toggle(c, "economy.infiniteKeys", R.string.nhsy2_key_label, R.string.nhsy2_key_desc),
                        toggle(c, "economy.infiniteRainbowKeys", R.string.nhsy2_rainbow_label, R.string.nhsy2_rainbow_desc)));
        return new MenuTab(MenuTabIds.GAMEPLAY, c.getString(R.string.tab_gameplay),
                "bolt", "violet", c.getString(R.string.kicker_gameplay),
                c.getString(R.string.tab_gameplay_desc), c.getString(R.string.tab_gameplay_subtitle),
                Arrays.asList(combat, resources));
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
