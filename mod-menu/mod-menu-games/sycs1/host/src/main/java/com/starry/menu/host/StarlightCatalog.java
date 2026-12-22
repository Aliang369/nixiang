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

/** 圣翼传说 定制1 私有菜单清单：game_id=sycs1。 */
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
        return new MenuManifest(1, "sycs1", context.getString(R.string.sycs1_app_name),
                context.getString(R.string.sycs1_app_name),
                context.getString(R.string.sycs1_catalog_subtitle),
                context.getString(R.string.sycs1_catalog_version),
                tabs);
    }

    private static MenuItem toggle(Context c, String id, String actionId, int label, int desc, Risk risk) {
        return MenuItem.builder(id, ItemType.TOGGLE)
                .actionId(actionId)
                .label(c.getString(label))
                .description(c.getString(desc))
                .defaultValue(Boolean.FALSE)
                .risk(risk)
                .build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuItem roulette = MenuItem.builder("roulette.reward", ItemType.DROPDOWN)
                .label(c.getString(R.string.sycs1_roulette_label))
                .description(c.getString(R.string.sycs1_roulette_desc))
                .defaultValue("0")
                .maxLength(128)
                .risk(Risk.LOW)
                .option("0", "灵魂×100")
                .option("1", "强化保护券×1")
                .option("2", "10钻石×20")
                .option("3", "抽奖券×2")
                .option("4", "神器碎片×100")
                .option("5", "BOSS结晶×100")
                .option("6", "500金币×100")
                .option("7", "10钻石×100")
                .option("8", "500金币×20")
                .option("9", "+15强化券")
                .option("10", "+13强化券")
                .option("11", "+12强化券")
                .option("12", "+11强化券")
                .build();
        MenuItem rouletteApply = MenuItem.builder("roulette.apply", ItemType.ACTION)
                .actionId("gameplay.roulette.apply")
                .label(c.getString(R.string.sycs1_roulette_apply_label))
                .description(c.getString(R.string.sycs1_roulette_apply_desc))
                .buttonLabel(c.getString(R.string.sycs1_roulette_apply_button))
                .tone(ActionTone.PRIMARY)
                .inputItemId("roulette.reward")
                .risk(Risk.LOW)
                .build();
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.sycs1_section_gameplay), Arrays.asList(
                        MenuItem.builder("combat.damageRate", ItemType.SLIDER)
                                .actionId("gameplay.combat.damageRate")
                                .label(c.getString(R.string.sycs1_damage_label))
                                .description(c.getString(R.string.sycs1_damage_desc))
                                .range(1d, 1000d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(100d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        toggle(c, "combat.invincible", "gameplay.combat.invincible",
                                R.string.sycs1_invincible_label, R.string.sycs1_invincible_desc, Risk.MEDIUM),
                        toggle(c, "combat.aoe", "gameplay.combat.aoe",
                                R.string.sycs1_aoe_label, R.string.sycs1_aoe_desc, Risk.MEDIUM),
                        toggle(c, "gem.synthesis", "gameplay.gem.synthesis",
                                R.string.sycs1_gem_label, R.string.sycs1_gem_desc, Risk.LOW),
                        toggle(c, "equip.socket3", "gameplay.equip.socket3",
                                R.string.sycs1_socket3_label, R.string.sycs1_socket3_desc, Risk.LOW),
                        toggle(c, "map.teleport", "gameplay.map.teleport",
                                R.string.sycs1_map_label, R.string.sycs1_map_desc, Risk.LOW),
                        roulette, rouletteApply,
                        toggle(c, "fish.auto", "gameplay.fish.auto",
                                R.string.sycs1_fish_auto_label, R.string.sycs1_fish_auto_desc, Risk.LOW),
                        toggle(c, "fish.rare", "gameplay.fish.rare",
                                R.string.sycs1_fish_rare_label, R.string.sycs1_fish_rare_desc, Risk.LOW))));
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
