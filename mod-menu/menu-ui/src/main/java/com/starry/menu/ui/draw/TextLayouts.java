package com.starry.menu.ui.draw;

import android.os.Build;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;

public final class TextLayouts {
    private TextLayouts() {
    }

    public static StaticLayout build(CharSequence text, TextPaint paint, int width, int maxLines, float lineMultiplier) {
        CharSequence safe = text == null ? "" : text;
        int w = Math.max(1, width);
        if (Build.VERSION.SDK_INT >= 23) {
            StaticLayout.Builder builder = StaticLayout.Builder.obtain(safe, 0, safe.length(), paint, w)
                    .setAlignment(Layout.Alignment.ALIGN_NORMAL)
                    .setLineSpacing(0f, lineMultiplier)
                    .setIncludePad(false);
            if (maxLines > 0) {
                builder.setMaxLines(maxLines).setEllipsize(TextUtils.TruncateAt.END);
            }
            return builder.build();
        }
        StaticLayout layout = new StaticLayout(safe, paint, w, Layout.Alignment.ALIGN_NORMAL,
                lineMultiplier, 0f, false);
        if (maxLines <= 0 || layout.getLineCount() <= maxLines) return layout;
        int end = layout.getLineEnd(maxLines - 1);
        CharSequence cut = safe.subSequence(0, Math.max(0, end - 1));
        for (int attempt = 0; attempt < 4; attempt++) {
            CharSequence ellipsized = TextUtils.ellipsize(cut.toString() + "…", paint, w, TextUtils.TruncateAt.END);
            StaticLayout next = new StaticLayout(ellipsized, paint, w, Layout.Alignment.ALIGN_NORMAL,
                    lineMultiplier, 0f, false);
            if (next.getLineCount() <= maxLines) return next;
            cut = cut.subSequence(0, Math.max(0, cut.length() - Math.max(1, cut.length() / 4)));
        }
        return new StaticLayout(cut, paint, w, Layout.Alignment.ALIGN_NORMAL, lineMultiplier, 0f, false);
    }
}
