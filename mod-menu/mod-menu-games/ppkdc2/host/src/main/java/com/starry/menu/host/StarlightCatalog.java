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

/** 跑跑卡丁车 1.48.2 定制2 私有菜单清单：game_id=ppkdc2。 */
public final class StarlightCatalog {
    private StarlightCatalog() { }

    public static MenuManifest build(Context context) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context),
                workshopTab(context),
                accountTab(context),
                preferencesTab(context),
                termsTab(context));
        return new MenuManifest(1, "ppkdc2", context.getString(R.string.ppkdc2_app_name),
                context.getString(R.string.ppkdc2_app_name),
                context.getString(R.string.ppkdc2_catalog_subtitle),
                context.getString(R.string.ppkdc2_catalog_version),
                tabs);
    }

    private static MenuItem input(Context c, String id, int label, int desc) {
        return MenuItem.builder(id, ItemType.INPUT)
                .label(c.getString(label))
                .description(c.getString(desc))
                .defaultValue("1.00")
                .maxLength(5)
                .placeholder("1.00")
                .risk(Risk.LOW)
                .build();
    }

    private static MenuItem apply(Context c, String id, String actionId, String target, int label, int desc) {
        return MenuItem.builder(id, ItemType.ACTION)
                .actionId(actionId)
                .label(c.getString(label))
                .description(c.getString(desc))
                .buttonLabel(c.getString(R.string.ppkdc2_apply_button))
                .tone(ActionTone.PRIMARY)
                .inputItemId(target)
                .risk(Risk.LOW)
                .build();
    }

    private static MenuItem extendInput(Context c, String id, int label, int desc) {
        return MenuItem.builder(id, ItemType.INPUT)
                .label(c.getString(label))
                .description(c.getString(desc))
                .defaultValue("0.00")
                .maxLength(5)
                .placeholder("0.00")
                .risk(Risk.LOW)
                .build();
    }

    private static MenuTab gameplayTab(Context c) {
        MenuItem shortcutsToggle = MenuItem.builder("workshop.shortcuts", ItemType.TOGGLE)
                .actionId("gameplay.workshop.shortcuts")
                .label(c.getString(R.string.ppkdc2_shortcuts_toggle_label))
                .description(c.getString(R.string.ppkdc2_shortcuts_toggle_desc))
                .defaultValue(Boolean.FALSE)
                .risk(Risk.LOW)
                .build();
        List<MenuSection> sections = Arrays.asList(
                new MenuSection("speed", c.getString(R.string.ppkdc2_section_gameplay), Arrays.asList(
                        input(c, "speed.normal.input", R.string.ppkdc2_normal_label, R.string.ppkdc2_normal_desc),
                        apply(c, "speed.normal.apply", "gameplay.custom.apply.speed.normal", "speed.normal.input",
                                R.string.ppkdc2_apply_normal_label, R.string.ppkdc2_apply_normal_desc),
                        input(c, "speed.nitro.input", R.string.ppkdc2_nitro_label, R.string.ppkdc2_nitro_desc),
                        apply(c, "speed.nitro.apply", "gameplay.custom.apply.speed.nitro", "speed.nitro.input",
                                R.string.ppkdc2_apply_nitro_label, R.string.ppkdc2_apply_nitro_desc),
                        extendInput(c, "nitro.extend.input", R.string.ppkdc2_extend_label, R.string.ppkdc2_extend_desc),
                        apply(c, "nitro.extend.apply", "gameplay.custom.apply.nitro.extend", "nitro.extend.input",
                                R.string.ppkdc2_apply_extend_label, R.string.ppkdc2_apply_extend_desc),
                        shortcutsToggle)),
                itemProbSection(c));
        return new MenuTab(MenuTabIds.GAMEPLAY,
                c.getString(R.string.tab_gameplay),
                "bolt", "violet",
                c.getString(R.string.kicker_gameplay),
                c.getString(R.string.tab_gameplay_desc),
                c.getString(R.string.tab_gameplay_subtitle),
                sections);
    }

    /**
     * 道具赛道具清单：TRandomItemRate 16 组道具赛随机权重行并集 28 项，
     * 加原有已实测的 3 个特殊道具（10061/10076/10078）；名称取 TEffectItem 官方道具名。
     * 不含纯特殊模式行、二阶/三阶内部阶段项。
     */
    public static final String[][] ITEM_PROB_ITEMS = new String[][] {
            {"10001", "氮气"},
            {"10003", "飞碟"},
            {"10005", "水炸弹"},
            {"10007", "护盾"},
            {"10008", "香蕉皮"},
            {"10010", "云雾"},
            {"10012", "磁铁"},
            {"10013", "导弹"},
            {"10015", "水苍蝇"},
            {"10017", "电磁波"},
            {"10018", "大魔王"},
            {"10019", "天使"},
            {"10020", "路障"},
            {"10022", "闪电"},
            {"10028", "超级导弹"},
            {"10033", "超级护盾"},
            {"10040", "弹簧伸缩手"},
            {"10061", "黄金导弹"},
            {"10076", "黄金氮气"},
            {"10077", "黄金护盾"},
            {"10078", "冰冻水苍蝇"},
            {"10094", "透视镜"},
            {"10150", "自爆水炸弹"},
            {"10155", "足球"},
            {"10159", "黑云"},
            {"10166", "胡萝卜导弹"},
            {"10171", "黄金水苍蝇"},
            {"10174", "自爆冰炸弹"},
            {"10180", "传送器"},
            {"10193", "礼物盒"},
            {"10197", "超级水苍蝇"},
    };
    private static MenuSection itemProbSection(Context c) {
        MenuItem.Builder sel = MenuItem.builder("itemprob.select", ItemType.DROPDOWN)
                .actionId("gameplay.itemprob.select")
                .label(c.getString(R.string.ppkdc2_itemprob_select_label))
                .description(c.getString(R.string.ppkdc2_itemprob_select_desc))
                .defaultValue(ITEM_PROB_ITEMS[0][0])
                .risk(Risk.LOW);
        for (int i = 0; i < ITEM_PROB_ITEMS.length; i++) {
            sel.option(ITEM_PROB_ITEMS[i][0], ITEM_PROB_ITEMS[i][1] + " (" + ITEM_PROB_ITEMS[i][0] + ")");
        }
        MenuItem selectDropdown = sel.build();
        MenuItem selectApply = MenuItem.builder("itemprob.select.apply", ItemType.ACTION)
                .actionId("gameplay.itemprob.select.apply")
                .label(c.getString(R.string.ppkdc2_itemprob_select_label))
                .description(c.getString(R.string.ppkdc2_itemprob_select_desc))
                .buttonLabel(c.getString(R.string.ppkdc2_itemprob_select_apply_button))
                .inputItemId("itemprob.select")
                .tone(ActionTone.PRIMARY)
                .risk(Risk.LOW)
                .build();
        MenuItem percentInput = MenuItem.builder("itemprob.percent.input", ItemType.INPUT)
                .label(c.getString(R.string.ppkdc2_itemprob_percent_label))
                .description(c.getString(R.string.ppkdc2_itemprob_percent_desc))
                .defaultValue("0")
                .maxLength(3)
                .placeholder("0-100")
                .risk(Risk.LOW)
                .build();
        MenuItem applyBtn = MenuItem.builder("itemprob.apply", ItemType.ACTION)
                .actionId("gameplay.custom.apply.itemprob")
                .label(c.getString(R.string.ppkdc2_itemprob_apply_label))
                .description(c.getString(R.string.ppkdc2_itemprob_apply_desc))
                .buttonLabel(c.getString(R.string.ppkdc2_apply_button))
                .inputItemId("itemprob.percent.input")
                .tone(ActionTone.PRIMARY)
                .risk(Risk.LOW)
                .build();
        MenuItem reset = MenuItem.builder("itemprob.reset", ItemType.ACTION)
                .actionId("gameplay.itemprob.reset")
                .label(c.getString(R.string.ppkdc2_itemprob_reset_label))
                .description(c.getString(R.string.ppkdc2_itemprob_reset_desc))
                .buttonLabel(c.getString(R.string.ppkdc2_itemprob_reset_button))
                .tone(ActionTone.GHOST)
                .risk(Risk.LOW)
                .build();
        return new MenuSection("itemprob", c.getString(R.string.ppkdc2_itemprob_section), Arrays.asList(
                selectDropdown, selectApply, percentInput, applyBtn, reset));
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
