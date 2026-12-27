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

/**
 * 战魂铭人私有菜单清单：game_id=zhmr，8 项功能（与 3.8.0 交付功能集逐项一致，无删减）。
 *
 * 功能 id 与 native ZhmrFeat 位号顺序绑定（见 ZhmrHooks 注释）；改动顺序必须同步三处：
 * 本文件 / ZhmrHooks.applyState / native ZhmrMod.h。
 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "zhmr", context.getString(R.string.zhmr_app_name),
                context.getString(R.string.zhmr_app_name),
                context.getString(R.string.zhmr_catalog_subtitle),
                context.getString(R.string.zhmr_catalog_version), tabs);
    }

    private static MenuItem toggle(Context c, String id, int label, int desc, Risk risk) {
        return MenuItem.builder(id, ItemType.TOGGLE)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .defaultValue(Boolean.FALSE).risk(risk).build();
    }

    private static MenuTab gameplayTab(Context c) {
        // 战斗 4 项 + 资源 4 项 = 8 项，顺序＝native 位号 1..8
        MenuSection combat = new MenuSection("combat", c.getString(R.string.zhmr_section_combat),
                Arrays.asList(
                        toggle(c, "combat.invincible", R.string.zhmr_god_label, R.string.zhmr_god_desc, Risk.MEDIUM),
                        toggle(c, "combat.oneHitKill", R.string.zhmr_onehit_label, R.string.zhmr_onehit_desc, Risk.HIGH),
                        toggle(c, "skill.infiniteSkill", R.string.zhmr_skill_label, R.string.zhmr_skill_desc, Risk.LOW),
                        toggle(c, "economy.infiniteCoin", R.string.zhmr_coin_label, R.string.zhmr_coin_desc, Risk.LOW)));
        MenuSection resources = new MenuSection("resources", c.getString(R.string.zhmr_section_resources),
                Arrays.asList(
                        toggle(c, "economy.infiniteCurrency", R.string.zhmr_currency_label, R.string.zhmr_currency_desc, Risk.HIGH),
                        toggle(c, "economy.infiniteItems", R.string.zhmr_items_label, R.string.zhmr_items_desc, Risk.HIGH),
                        toggle(c, "unlock.allHeroesAndSkills", R.string.zhmr_unlock_label, R.string.zhmr_unlock_desc, Risk.HIGH),
                        toggle(c, "unlock.allSkins", R.string.zhmr_skin_label, R.string.zhmr_skin_desc, Risk.MEDIUM)));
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
