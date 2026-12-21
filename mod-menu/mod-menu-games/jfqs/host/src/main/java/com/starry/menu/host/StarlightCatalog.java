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

/** 疾风骑士私有菜单清单：game_id=jfqs；严格 15 项游戏功能，默认全部关闭。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "jfqs", context.getString(R.string.jfqs_app_name),
                context.getString(R.string.jfqs_app_name),
                context.getString(R.string.jfqs_catalog_subtitle),
                context.getString(R.string.jfqs_catalog_version), tabs);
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

    private static MenuTab gameplayTab(Context c) {
        MenuSection combat = new MenuSection("combat", c.getString(R.string.jfqs_section_combat),
                Arrays.asList(
                        slider(c, "combat.damageMultiplier", R.string.jfqs_damage_label, R.string.jfqs_damage_desc, 100),
                        toggle(c, "combat.invincible", R.string.jfqs_invincible_label, R.string.jfqs_invincible_desc),
                        toggle(c, "economy.infiniteCurrency", R.string.jfqs_money_label, R.string.jfqs_money_desc),
                        slider(c, "movement.speed", R.string.jfqs_move_label, R.string.jfqs_move_desc, 20),
                        toggle(c, "skills.infinite", R.string.jfqs_skill_label, R.string.jfqs_skill_desc),
                        toggle(c, "movement.infiniteJump", R.string.jfqs_jump_label, R.string.jfqs_jump_desc),
                        toggle(c, "ads.noAds", R.string.jfqs_noad_label, R.string.jfqs_noad_desc),
                        toggle(c, "enhance.alwaysSuccess", R.string.jfqs_enhance_label, R.string.jfqs_enhance_desc)));
        MenuSection unlock = new MenuSection("unlock", c.getString(R.string.jfqs_section_unlock),
                Arrays.asList(
                        toggle(c, "unlock.characters", R.string.jfqs_char_label, R.string.jfqs_char_desc),
                        toggle(c, "unlock.skins", R.string.jfqs_skin_label, R.string.jfqs_skin_desc),
                        toggle(c, "unlock.weapons", R.string.jfqs_weapon_label, R.string.jfqs_weapon_desc),
                        toggle(c, "unlock.pets", R.string.jfqs_pet_label, R.string.jfqs_pet_desc),
                        toggle(c, "unlock.artifacts", R.string.jfqs_artifact_label, R.string.jfqs_artifact_desc),
                        toggle(c, "unlock.skills", R.string.jfqs_unlockskill_label, R.string.jfqs_unlockskill_desc),
                        toggle(c, "unlock.synergies", R.string.jfqs_synergy_label, R.string.jfqs_synergy_desc)));
        return new MenuTab(MenuTabIds.GAMEPLAY, c.getString(R.string.tab_gameplay),
                "bolt", "violet", c.getString(R.string.kicker_gameplay),
                c.getString(R.string.tab_gameplay_desc), c.getString(R.string.tab_gameplay_subtitle),
                Arrays.asList(combat, unlock));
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
