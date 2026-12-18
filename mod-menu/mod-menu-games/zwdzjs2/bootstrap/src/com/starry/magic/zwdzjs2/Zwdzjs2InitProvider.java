package com.starry.magic.zwdzjs2;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.util.Log;

/** 启动入口：只负责拉起签名块载荷，不替换官方 Application。 */
public final class Zwdzjs2InitProvider extends ContentProvider {
    @Override
    public boolean onCreate() {
        try {
            Zwdzjs2PayloadLoader.start(getContext());
        } catch (Throwable t) {
            Log.e("Zwdzjs2", "provider start failed", t);
        }
        return true;
    }

    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) { return null; }
    @Override public String getType(Uri uri) { return null; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String selection, String[] selectionArgs) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) { return 0; }
}
