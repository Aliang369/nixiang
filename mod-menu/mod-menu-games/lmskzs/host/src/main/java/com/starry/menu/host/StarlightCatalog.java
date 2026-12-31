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

/** 绿梦：时空之声私有菜单清单：game_id=lmskzs，固定旧五项功能（自定义血量/全局变速/伤害倍率/无限技能/无限跳跃）。 */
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
        return new MenuManifest(1, "lmskzs", context.getString(R.string.lmskzs_app_name),
                context.getString(R.string.lmskzs_app_name),
                context.getString(R.string.lmskzs_catalog_subtitle),
                context.getString(R.string.lmskzs_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c) {
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.lmskzs_section_gameplay), Arrays.asList(
                        MenuItem.builder("player.customHp", ItemType.INPUT)
                                .label(c.getString(R.string.lmskzs_hp_label))
                                .description(c.getString(R.string.lmskzs_hp_desc))
                                .defaultValue("0")
                                .maxLength(9)
                                .placeholder(c.getString(R.string.lmskzs_hp_placeholder))
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("player.customHp.apply", ItemType.ACTION)
                                .actionId("gameplay.custom.apply")
                                .label(c.getString(R.string.lmskzs_hp_label))
                                .description(c.getString(R.string.lmskzs_hp_desc))
                                .buttonLabel("应用")
                                .tone(ActionTone.PRIMARY)
                                .inputItemId("player.customHp")
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("movement.globalSpeed", ItemType.SLIDER)
                                .actionId("gameplay.movement.globalSpeed")
                                .label(c.getString(R.string.lmskzs_speed_label))
                                .description(c.getString(R.string.lmskzs_speed_desc))
                                .range(1d, 10d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.MEDIUM)
                                .build(),
                        MenuItem.builder("combat.damageMultiplier", ItemType.SLIDER)
                                .actionId("gameplay.combat.damageMultiplier")
                                .label(c.getString(R.string.lmskzs_damage_label))
                                .description(c.getString(R.string.lmskzs_damage_desc))
                                .range(1d, 1000d, 1d)
                                .unit("x")
                                .decimals(0)
                                .defaultValue(1d)
                                .risk(Risk.HIGH)
                                .build(),
                        MenuItem.builder("player.infiniteSkill", ItemType.TOGGLE)
                                .actionId("gameplay.player.infiniteSkill")
                                .label(c.getString(R.string.lmskzs_skill_label))
                                .description(c.getString(R.string.lmskzs_skill_desc))
                                .defaultValue(Boolean.FALSE)
                                .build(),
                        MenuItem.builder("player.infiniteJump", ItemType.TOGGLE)
                                .actionId("gameplay.player.infiniteJump")
                                .label(c.getString(R.string.lmskzs_jump_label))
                                .description(c.getString(R.string.lmskzs_jump_desc))
                                .defaultValue(Boolean.FALSE)
                                .build())));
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
