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

/** 勇士之心私有菜单清单：game_id=yszx，严格 11 项功能。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }
    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(gameplayTab(context), workshopTab(context), accountTab(context), preferencesTab(context), termsTab(context));
        return new MenuManifest(1, "yszx", context.getString(R.string.yszx_app_name), context.getString(R.string.yszx_app_name), context.getString(R.string.yszx_catalog_subtitle), context.getString(R.string.yszx_catalog_version), tabs);
    }
    private static MenuItem toggle(Context c, String id, String action, int label, int desc, Risk risk) {
        return MenuItem.builder(id, ItemType.TOGGLE).actionId(action).label(c.getString(label)).description(c.getString(desc)).defaultValue(Boolean.FALSE).risk(risk).build();
    }
    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(new MenuSection("gameplay", c.getString(R.string.yszx_section_gameplay), Arrays.asList(
                MenuItem.builder("combat.damageMultiplier", ItemType.SLIDER).actionId("gameplay.combat.damageMultiplier").label(c.getString(R.string.yszx_damage_label)).description(c.getString(R.string.yszx_damage_desc)).range(1d, 50d, 1d).unit("x").decimals(0).defaultValue(1d).risk(Risk.MEDIUM).build(),
                toggle(c, "combat.instantKill", "gameplay.combat.instantKill", R.string.yszx_kill_label, R.string.yszx_kill_desc, Risk.HIGH),
                toggle(c, "combat.godMode", "gameplay.combat.godMode", R.string.yszx_god_label, R.string.yszx_god_desc, Risk.MEDIUM),
                toggle(c, "combat.infiniteSkill", "gameplay.combat.infiniteSkill", R.string.yszx_skill_label, R.string.yszx_skill_desc, Risk.MEDIUM),
                MenuItem.builder("movement.speedMultiplier", ItemType.SLIDER).actionId("gameplay.movement.speedMultiplier").label(c.getString(R.string.yszx_move_label)).description(c.getString(R.string.yszx_move_desc)).range(1d, 10d, 1d).unit("x").decimals(0).defaultValue(1d).build(),
                MenuItem.builder("combat.battleSpeed", ItemType.SLIDER).actionId("gameplay.combat.battleSpeed").label(c.getString(R.string.yszx_bspeed_label)).description(c.getString(R.string.yszx_bspeed_desc)).range(1d, 5d, 1d).unit("x").decimals(0).defaultValue(1d).build(),
                toggle(c, "combat.autoBattle", "gameplay.combat.autoBattle", R.string.yszx_auto_label, R.string.yszx_auto_desc, Risk.MEDIUM),
                toggle(c, "unlock.goldCard", "gameplay.unlock.goldCard", R.string.yszx_gold_label, R.string.yszx_gold_desc, Risk.MEDIUM),
                toggle(c, "auto.repeatChallenge", "gameplay.auto.repeatChallenge", R.string.yszx_repeat_label, R.string.yszx_repeat_desc, Risk.MEDIUM),
                toggle(c, "auto.sell", "gameplay.auto.sell", R.string.yszx_sell_label, R.string.yszx_sell_desc, Risk.MEDIUM),
                toggle(c, "auto.decompose", "gameplay.auto.decompose", R.string.yszx_deco_label, R.string.yszx_deco_desc, Risk.MEDIUM)
        )));
        return new MenuTab(MenuTabIds.GAMEPLAY, c.getString(R.string.tab_gameplay), "bolt", "violet", c.getString(R.string.kicker_gameplay), c.getString(R.string.tab_gameplay_desc), c.getString(R.string.tab_gameplay_subtitle), sections);
    }
    private static MenuTab workshopTab(Context c) { return new MenuTab(MenuTabIds.WORKSHOP, c.getString(R.string.tab_workshop), "sparkle", "mint", c.getString(R.string.kicker_workshop), c.getString(R.string.tab_workshop_desc), c.getString(R.string.tab_workshop_subtitle), Collections.<MenuSection>emptyList()); }
    private static MenuTab accountTab(Context c) { return new MenuTab(MenuTabIds.ACCOUNT, c.getString(R.string.tab_account), "user", "gold", c.getString(R.string.kicker_account), c.getString(R.string.tab_account_desc), c.getString(R.string.tab_account_subtitle), Collections.<MenuSection>emptyList()); }
    private static MenuTab preferencesTab(Context c) { return new MenuTab(MenuTabIds.PREFERENCES, c.getString(R.string.tab_preferences), "sliders", "cyan", c.getString(R.string.kicker_preferences), c.getString(R.string.tab_preferences_desc), c.getString(R.string.tab_preferences_subtitle), Collections.<MenuSection>emptyList()); }
    private static MenuTab termsTab(Context c) { return new MenuTab(MenuTabIds.TERMS, c.getString(R.string.tab_terms), "shield", "pink", c.getString(R.string.kicker_terms), c.getString(R.string.tab_terms_desc), c.getString(R.string.tab_terms_subtitle), Collections.<MenuSection>emptyList()); }
}
