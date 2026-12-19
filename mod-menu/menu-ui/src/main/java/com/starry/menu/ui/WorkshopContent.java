package com.starry.menu.ui;

import android.content.Context;
import android.view.View;

/**
 * 创意工坊自定义内容入口：游戏私有宿主在初始化菜单前安装一个工厂，
 * 用来渲染该游戏专属的创意工坊页面（地图传送等）。未安装时沿用模板占位页。
 */
public final class WorkshopContent {
    public interface Provider {
        View create(Context menuContext);
    }

    private static volatile Provider sProvider;

    private WorkshopContent() {
    }

    public static void install(Provider provider) {
        sProvider = provider;
    }

    public static void clear() {
        sProvider = null;
    }

    public static Provider provider() {
        return sProvider;
    }
}
