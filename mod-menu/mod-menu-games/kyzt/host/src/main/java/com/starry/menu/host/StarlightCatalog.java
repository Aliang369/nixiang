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

/** 旷野征途私有菜单清单：game_id=kyzt；严格 7 项游戏功能（旧契约 1/2/3/5/6/7/8），默认全部关闭。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context), workshopTab(context), accountTab(context),
                preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "kyzt", context.getString(R.string.kyzt_app_name),
                context.getString(R.string.kyzt_app_name),
                context.getString(R.string.kyzt_catalog_subtitle),
                context.getString(R.string.kyzt_catalog_version), tabs);
    }

    private static MenuItem action(Context c, String id, int label, int desc, int buttonLabel) {
        return MenuItem.builder(id, ItemType.ACTION)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .buttonLabel(c.getString(buttonLabel)).tone(ActionTone.PRIMARY)
                .risk(Risk.MEDIUM).build();
    }

    private static MenuItem toggle(Context c, String id, int label, int desc) {
        return MenuItem.builder(id, ItemType.TOGGLE)
                .actionId(id).label(c.getString(label)).description(c.getString(desc))
                .defaultValue(Boolean.FALSE).risk(Risk.MEDIUM).build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuSection economy = new MenuSection("economy", c.getString(R.string.kyzt_section_economy),
                Arrays.asList(
                        action(c, "economy.gold9999", R.string.kyzt_gold_label, R.string.kyzt_gold_desc, R.string.kyzt_plus9999),
                        action(c, "economy.diamond9999", R.string.kyzt_diamond_label, R.string.kyzt_diamond_desc, R.string.kyzt_plus9999),
                        action(c, "economy.point9999", R.string.kyzt_point_label, R.string.kyzt_point_desc, R.string.kyzt_plus9999)));
        MenuSection combat = new MenuSection("combat", c.getString(R.string.kyzt_section_combat),
                Arrays.asList(
                        toggle(c, "gameplay.speed", R.string.kyzt_speed_label, R.string.kyzt_speed_desc),
                        toggle(c, "combat.invincible", R.string.kyzt_invincible_label, R.string.kyzt_invincible_desc),
                        toggle(c, "combat.damage100", R.string.kyzt_damage100_label, R.string.kyzt_damage100_desc),
                        toggle(c, "ads.noAds", R.string.kyzt_noad_label, R.string.kyzt_noad_desc)));
        return new MenuTab(MenuTabIds.GAMEPLAY, c.getString(R.string.tab_gameplay),
                "bolt", "violet", c.getString(R.string.kicker_gameplay),
                c.getString(R.string.tab_gameplay_desc), c.getString(R.string.tab_gameplay_subtitle),
                Arrays.asList(economy, combat));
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
