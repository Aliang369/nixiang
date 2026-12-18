package com.starry.menu.ui.view;

import android.content.Context;

import com.starry.menu.host.guard.GuardCacheStore;
import com.starry.menu.ui.R;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/** 客户端「使用条款」弹窗内容：默认取本地文案，联网后使用后台设置页配置的缓存。 */
final class TermsContent {
    private static final String PREFS = "starlight_terms";
    private static final String KEY_JSON = "json";
    private static final int MAX_LINES = 8;

    final String title;
    final String subtitle;
    final String highlight;
    final List<String> lines;
    final String email;

    private TermsContent(String title, String subtitle, String highlight, List<String> lines, String email) {
        this.title = title;
        this.subtitle = subtitle;
        this.highlight = highlight;
        this.lines = lines;
        this.email = email;
    }

    static TermsContent load(Context context) {
        String defTitle = context.getString(R.string.terms_dialog_title);
        String defSubtitle = context.getString(R.string.terms_dialog_subtitle);
        String defHighlight = context.getString(R.string.terms_line_highlight);
        List<String> defLines = new ArrayList<String>();
        defLines.add(context.getString(R.string.terms_line_1));
        defLines.add(context.getString(R.string.terms_line_2));
        defLines.add(context.getString(R.string.terms_line_3));
        defLines.add(context.getString(R.string.terms_line_4));
        defLines.add(context.getString(R.string.terms_line_5));
        String defEmail = context.getString(R.string.terms_email_default);
        String title = defTitle, subtitle = defSubtitle, highlight = defHighlight, email = defEmail;
        List<String> lines = defLines;
        try {
            String raw = GuardCacheStore.readString(context, "terms");
            if (raw != null && !raw.isEmpty()) {
                JSONObject obj = new JSONObject(raw);
                String t = obj.optString("title", "").trim();
                if (!t.isEmpty()) title = t;
                subtitle = obj.optString("subtitle", "").trim();
                String h = obj.optString("highlight", "").trim();
                if (!h.isEmpty()) highlight = h;
                String e = obj.optString("email", "").trim();
                if (!e.isEmpty()) email = e;
                JSONArray arr = obj.optJSONArray("lines");
                if (arr != null) {
                    List<String> parsed = new ArrayList<String>();
                    for (int i = 0; i < arr.length() && parsed.size() < MAX_LINES; i++) {
                        String line = arr.optString(i, "").trim();
                        if (!line.isEmpty()) parsed.add(line);
                    }
                    if (!parsed.isEmpty()) lines = parsed;
                }
            }
        } catch (Throwable ignored) {
        }
        return new TermsContent(title, subtitle, highlight, lines, email);
    }
}
