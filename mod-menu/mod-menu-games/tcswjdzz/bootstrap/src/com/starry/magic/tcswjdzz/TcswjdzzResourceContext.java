package com.starry.magic.tcswjdzz;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.AssetManager;
import android.content.res.Resources;

/** 用 payload APK 的资源覆盖 getResources/getAssets；其余能力委托游戏 Context。 */
public final class TcswjdzzResourceContext extends ContextWrapper {
    private final AssetManager assets;
    private final Resources resources;
    private Resources.Theme theme;

    public TcswjdzzResourceContext(Context base, AssetManager assets, Resources resources) {
        super(base);
        this.assets = assets;
        this.resources = resources;
    }

    @Override public Resources getResources() { return resources; }
    @Override public AssetManager getAssets() { return assets; }
    @Override public Context getApplicationContext() { return this; }

    @Override
    public Resources.Theme getTheme() {
        if (theme == null) {
            theme = resources.newTheme();
            try { theme.setTo(getBaseContext().getTheme()); } catch (Throwable ignored) { }
        }
        return theme;
    }
}
