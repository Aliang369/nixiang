package com.starry.magic.blfx;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.util.Log;

/** 爆裂防线启动入口：只负责拉起签名块载荷，不替换官方 Application / appComponentFactory。 */
public final class BlfxInitProvider extends ContentProvider {
    @Override
    public boolean onCreate() {
        try {
            BlfxPayloadLoader.start(getContext());
        } catch (Throwable t) {
            Log.e("Blfx", "provider start failed", t);
        }
        return true;
    }

    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) { return null; }
    @Override public String getType(Uri uri) { return null; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String selection, String[] selectionArgs) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) { return 0; }
}
