package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.ViewGroup;

import com.starry.menu.model.MenuTab;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

/** Right side: a title bar with a round close button, then the scrollable content. */
public final class MenuMainView extends ViewGroup {
    public interface Listener {
        void onCloseRequested();
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint;
    private final RectF closeRect = new RectF();
    private final RectF closeTouch = new RectF();
    private final RectF dividerRect = new RectF();
    private final RectF iconRect = new RectF();
    private final MenuContentView contentView;
    private MenuController controller;
    private MenuTab tab;
    private AccentPalette accent = AccentPalette.VIOLET;
    private boolean motionEnabled = true;
    private boolean closePressed;
    private boolean portrait;
    private float closePressScale = 1f;
    private int headerHeight;
    private Listener listener;

    public MenuMainView(Context context) {
        super(context);
        this.context = context;
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        titlePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        titlePaint.setTextSize(StarTokens.sp(context, 22f));
        titlePaint.setTypeface(StarTokens.BOLD);
        borderPaint.setStyle(Paint.Style.STROKE);
        contentView = new MenuContentView(context);
        addView(contentView);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void bind(MenuController menuController, MenuTab menuTab, AccentPalette palette,
                     boolean motion, FeatureCardView.Host host, AccountPageView.Listener accountListener,
                     SettingsPageView.Listener settingsListener) {
        this.controller = menuController;
        this.tab = menuTab;
        this.accent = palette;
        this.motionEnabled = motion;
        contentView.bind(menuController, menuTab, palette, motion, host, accountListener, settingsListener);
        requestLayout();
        invalidate();
    }

    public void setTab(MenuTab menuTab, AccentPalette palette, boolean motion, FeatureCardView.Host host,
                       AccountPageView.Listener accountListener, SettingsPageView.Listener settingsListener) {
        bind(controller, menuTab, palette, motion, host, accountListener, settingsListener);
    }

    public void refresh() {
        contentView.refresh();
        invalidate();
    }

    public void refreshCard(String itemId) {
        contentView.refreshCard(itemId);
    }

    public void refreshNotice() {
        contentView.requestLayout();
        contentView.invalidate();
        invalidate();
    }

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        contentView.setMotionEnabled(motion);
        invalidate();
    }


    public void setPortrait(boolean value) {
        portrait = value;
        contentView.setPortrait(value);
    }

    public void ensureCardVisible(FeatureCardView card) {
        contentView.ensureCardVisible(card);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        headerHeight = (int) dp(72f);
        int contentHeight = Math.max(0, height - headerHeight);
        contentView.setPortrait(portrait);
        contentView.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(contentHeight, MeasureSpec.EXACTLY));
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = getWidth();
        int height = getHeight();
        contentView.layout(0, headerHeight, width, height);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int width = getWidth();
        // divider under the title bar: inset to align with content, soft gradient hairline
        float dividerInset = dp(20f);
        float dividerRight = width - dividerInset;
        if (dividerRight > dividerInset) {
            dividerRect.set(dividerInset, headerHeight - dp(1f), dividerRight, headerHeight);
            paint.setColor(0xFFFFFFFF);
            paint.setShader(new LinearGradient(dividerInset, 0f, dividerRight, 0f,
                    new int[] { 0x00DDD6FE, StarTokens.alpha(0xFFDDD6FE, 0.16f),
                            StarTokens.alpha(0xFFBAE6FD, 0.20f), StarTokens.alpha(0xFFF472B6, 0.10f), 0x00F472B6 },
                    new float[] { 0f, 0.26f, 0.62f, 0.86f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(dividerRect, dp(0.5f), dp(0.5f), paint);
            paint.setShader(null);
        }

        if (tab != null) {
            float left = dp(20f);
            titlePaint.setTextSize(StarTokens.sp(context, 22f));
            float maxTitle = width - left - dp(68f);
            titlePaint.setAlpha(255);
            titlePaint.setShader(new LinearGradient(left, 0f, left + dp(190f), 0f,
                    new int[] { 0xFFFFFFFF, 0xFFDDD6FE, 0xFFBAE6FD, 0xFFFFFFFF },
                    new float[] { 0.22f, 0.48f, 0.76f, 1f }, Shader.TileMode.CLAMP));
            CharSequence title = TextUtils.ellipsize(tab.label(), titlePaint, Math.max(dp(40f), maxTitle), TextUtils.TruncateAt.END);
            float baseline = headerHeight / 2f - (titlePaint.ascent() + titlePaint.descent()) / 2f;
            canvas.drawText(title, 0, title.length(), left, baseline, titlePaint);
            titlePaint.setShader(null);
        }

        // round close button
        float radius = dp(18f);
        float cx = width - dp(18f) - radius;
        float cy = headerHeight / 2f;
        closeRect.set(cx - radius, cy - radius, cx + radius, cy + radius);
        closeTouch.set(cx - dp(24f), cy - dp(24f), cx + dp(24f), cy + dp(24f));
        canvas.save();
        canvas.scale(closePressScale, closePressScale, cx, cy);
        paint.setColor(closePressed ? StarTokens.alpha(0xFFFFFFFF, 0.07f) : 0x00000000);
        canvas.drawCircle(cx, cy, radius, paint);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, closePressed ? 0.5f : 0.3f));
        canvas.drawCircle(cx, cy, radius, borderPaint);
        float iconSize = radius * 0.92f;
        iconRect.set(cx - iconSize / 2f, cy - iconSize / 2f, cx + iconSize / 2f, cy + iconSize / 2f);
        StarIcons.draw(canvas, "close", iconRect, StarTokens.INK_SOFT, iconStroke, iconFill);
        canvas.restore();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                if (closeTouch.contains(event.getX(), event.getY())) {
                    closePressed = true;
                    closePressScale = motionEnabled ? 0.93f : 1f;
                    invalidate();
                    return true;
                }
                break;
            case MotionEvent.ACTION_MOVE:
                if (closePressed) {
                    boolean inside = closeTouch.contains(event.getX(), event.getY());
                    if (!inside) { closePressed = false; closePressScale = 1f; invalidate(); }
                    return true;
                }
                break;
            case MotionEvent.ACTION_UP:
                if (closePressed) {
                    closePressed = false;
                    closePressScale = 1f;
                    invalidate();
                    if (closeTouch.contains(event.getX(), event.getY())) {
                        performClick();
                        if (listener != null) listener.onCloseRequested();
                    }
                    return true;
                }
                break;
            case MotionEvent.ACTION_CANCEL:
                if (closePressed) {
                    closePressed = false;
                    closePressScale = 1f;
                    invalidate();
                    return true;
                }
                break;
            default:
                break;
        }
        return super.onTouchEvent(event);
    }
}
