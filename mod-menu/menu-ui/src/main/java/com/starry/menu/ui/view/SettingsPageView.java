package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.ViewGroup;

import com.starry.menu.model.ActionTone;
import com.starry.menu.ui.R;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

/** Settings tab page: one-line feature rows for hiding the menu and exiting the menu process. */
public final class SettingsPageView extends ViewGroup {
    public interface Listener {
        void onHideRequested();
        void onExitRequested();
    }

    private static final float PAD = 14f;
    private static final float ROW_HEIGHT = 66f;
    private static final float GAP = 12f;
    private static final float TOP = 14f;
    private static final float BUTTON_WIDTH = 78f;
    private static final float BUTTON_HEIGHT = 34f;

    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint;
    private final TextPaint descPaint;
    private final RectF cardRect = new RectF();
    private final RectF borderRect = new RectF();
    private final String hideTitle;
    private final String exitTitle;
    private final String hideDesc;
    private final String exitDesc;
    private final GlassButton hideButton;
    private final GlassButton exitButton;
    private Listener listener;
    private float contentHeight;

    public SettingsPageView(Context context) {
        super(context);
        density = StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        titlePaint = textPaint(0xFFFBF9FF, StarTokens.sp(context, 13.5f), StarTokens.MEDIUM);
        descPaint = textPaint(StarTokens.alpha(0xFFCECCE4, 0.84f), StarTokens.sp(context, 11f), StarTokens.SANS);
        borderPaint.setStyle(Paint.Style.STROKE);
        hideTitle = context.getString(R.string.settings_hide_title);
        exitTitle = context.getString(R.string.settings_exit_title);
        hideDesc = context.getString(R.string.settings_hide_desc);
        exitDesc = context.getString(R.string.settings_exit_desc);
        hideButton = new GlassButton(context);
        hideButton.setLabel(context.getString(R.string.settings_hide_button));
        hideButton.setTone(ActionTone.GHOST);
        hideButton.setListener(new GlassButton.Listener() {
            @Override
            public void onClick(GlassButton button) {
                if (listener != null) listener.onHideRequested();
            }
        });
        exitButton = new GlassButton(context);
        exitButton.setLabel(context.getString(R.string.settings_exit_button));
        exitButton.setTone(ActionTone.DANGER);
        exitButton.setListener(new GlassButton.Listener() {
            @Override
            public void onClick(GlassButton button) {
                if (listener != null) listener.onExitRequested();
            }
        });
        addView(hideButton);
        addView(exitButton);
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface typeface) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(typeface);
        return p;
    }

    private float dp(float v) { return v * density; }

    public void bind(AccentPalette palette, boolean motion, Listener pageListener) {
        this.listener = pageListener;
        requestLayout();
        invalidate();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (width <= 0) width = getResources().getDisplayMetrics().widthPixels;
        int btnW = (int) dp(BUTTON_WIDTH);
        int btnH = (int) dp(BUTTON_HEIGHT);
        hideButton.measure(MeasureSpec.makeMeasureSpec(btnW, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(btnH, MeasureSpec.EXACTLY));
        exitButton.measure(MeasureSpec.makeMeasureSpec(btnW, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(btnH, MeasureSpec.EXACTLY));
        contentHeight = dp(TOP) + dp(ROW_HEIGHT) * 2f + dp(GAP) + dp(TOP);
        setMeasuredDimension(width, (int) Math.ceil(contentHeight));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = getWidth();
        float cardLeft = dp(20f);
        float cardRight = width - dp(20f);
        float top = dp(TOP);
        int btnW = hideButton.getMeasuredWidth();
        int btnH = hideButton.getMeasuredHeight();
        int btnLeft = Math.round(cardRight - dp(PAD) - btnW);
        int hideTop = Math.round(top + (dp(ROW_HEIGHT) - btnH) / 2f);
        hideButton.layout(btnLeft, hideTop, btnLeft + btnW, hideTop + btnH);
        float exitTop = top + dp(ROW_HEIGHT) + dp(GAP);
        int exitBtnTop = Math.round(exitTop + (dp(ROW_HEIGHT) - btnH) / 2f);
        exitButton.layout(btnLeft, exitBtnTop, btnLeft + btnW, exitBtnTop + btnH);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float top = dp(TOP);
        drawRow(canvas, top, hideTitle, hideDesc, hideButton);
        drawRow(canvas, top + dp(ROW_HEIGHT) + dp(GAP), exitTitle, exitDesc, exitButton);
    }

    private void drawRow(Canvas canvas, float top, String title, String desc, GlassButton button) {
        int width = getWidth();
        float left = dp(20f);
        float right = width - dp(20f);
        float bottom = top + dp(ROW_HEIGHT);
        float radius = dp(20f);
        cardRect.set(left, top, right, bottom);
        paint.setShader(null);
        paint.setAlpha(255);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.055f));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(0f, top, 0f, top + dp(22f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.07f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        float stroke = dp(1f);
        float inset = stroke / 2f;
        borderRect.set(left + inset, top + inset, right - inset, bottom - inset);
        borderPaint.setStrokeWidth(stroke);
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.13f));
        canvas.drawRoundRect(borderRect, Math.max(0f, radius - inset), Math.max(0f, radius - inset), borderPaint);

        float tx = left + dp(PAD);
        float buttonGap = dp(10f);
        float descMaxWidth = Math.max(dp(20f), button.getLeft() - buttonGap - tx);
        float titleHeight = titlePaint.descent() - titlePaint.ascent();
        float descHeight = descPaint.descent() - descPaint.ascent();
        float textHeight = titleHeight + dp(3f) + descHeight;
        float textTop = top + (dp(ROW_HEIGHT) - textHeight) / 2f;
        CharSequence titleText = TextUtils.ellipsize(title, titlePaint, descMaxWidth, TextUtils.TruncateAt.END);
        canvas.drawText(titleText, 0, titleText.length(), tx, textTop - titlePaint.ascent(), titlePaint);
        CharSequence descText = TextUtils.ellipsize(desc, descPaint, descMaxWidth, TextUtils.TruncateAt.END);
        float descTop = textTop + titleHeight + dp(3f);
        canvas.drawText(descText, 0, descText.length(), tx, descTop - descPaint.ascent(), descPaint);
    }
}
