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

/** 火力苏打私有菜单清单：game_id=hlsd，仅两项功能（追踪部位下拉 + 透视显敌开关）。 */
public final class StarlightCatalog {
    private StarlightCatalog() {
    }

    public static MenuManifest build(Context context) {
        return build(context, false);
    }

    /** 仅供菜单 UI 使用：下拉是草稿控件，需绑定应用动作才提交；本作改用分段控件即时提交。 */
    public static MenuManifest buildUi(Context context) {
        return build(context, true);
    }

    private static MenuManifest build(Context context, boolean uiChoice) {
        List<MenuTab> tabs = Arrays.asList(
                gameplayTab(context, uiChoice),
                workshopTab(context),
                accountTab(context),
                preferencesTab(context),
                termsTab(context));
        return new MenuManifest(1, "hlsd", context.getString(R.string.hlsd_app_name),
                context.getString(R.string.hlsd_app_name),
                context.getString(R.string.hlsd_catalog_subtitle),
                context.getString(R.string.hlsd_catalog_version),
                tabs);
    }

    private static MenuTab gameplayTab(Context c, boolean uiChoice) {
        MenuItem trackPart = MenuItem.builder("aim.trackPart",
                        uiChoice ? ItemType.CHOICE : ItemType.DROPDOWN)
                .actionId("aim.trackPart")
                .label(c.getString(R.string.hlsd_track_label))
                .description(c.getString(R.string.hlsd_track_desc))
                .defaultValue("0")
                .maxLength(128)
                .risk(Risk.MEDIUM)
                .option("0", c.getString(R.string.hlsd_track_off))
                .option("1", c.getString(R.string.hlsd_track_chest))
                .option("2", c.getString(R.string.hlsd_track_belly))
                .option("3", c.getString(R.string.hlsd_track_waist))
                .option("4", c.getString(R.string.hlsd_track_leg))
                .option("5", c.getString(R.string.hlsd_track_head))
                .option("6", c.getString(R.string.hlsd_track_random))
                .build();
        MenuItem esp = MenuItem.builder("esp.showEnemy", ItemType.TOGGLE)
                .actionId("esp.showEnemy")
                .label(c.getString(R.string.hlsd_esp_label))
                .description(c.getString(R.string.hlsd_esp_desc))
                .defaultValue(Boolean.FALSE)
                .risk(Risk.MEDIUM)
                .build();
        List<MenuSection> sections = Collections.singletonList(
                new MenuSection("gameplay", c.getString(R.string.hlsd_section_gameplay), Arrays.asList(trackPart, esp)));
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
