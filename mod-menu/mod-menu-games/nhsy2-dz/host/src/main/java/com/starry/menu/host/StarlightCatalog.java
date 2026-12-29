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

/** 霓虹深渊2（定制）私有菜单清单：game_id=nhsy2-dz；4 项功能（无敌/无限跳/武器升级/解锁全部角色）。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "nhsy2-dz", context.getString(R.string.nhsy2dz_app_name),
                context.getString(R.string.nhsy2dz_app_name),
                context.getString(R.string.nhsy2dz_catalog_subtitle),
                context.getString(R.string.nhsy2dz_catalog_version), tabs);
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
        MenuSection combat = new MenuSection("combat", c.getString(R.string.nhsy2dz_section_combat),
                Arrays.asList(
                        toggle(c, "combat.invincible", R.string.nhsy2dz_invincible_label, R.string.nhsy2dz_invincible_desc),
                        toggle(c, "movement.infiniteJump", R.string.nhsy2dz_jump_label, R.string.nhsy2dz_jump_desc),
                        action(c, "weapon.upgrade", R.string.nhsy2dz_weapon_label, R.string.nhsy2dz_weapon_desc, R.string.nhsy2dz_weapon_action),
                        toggle(c, "unlock.allCharacters", R.string.nhsy2dz_char_label, R.string.nhsy2dz_char_desc)));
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
