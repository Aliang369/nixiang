package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.net.Uri;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.ViewGroup;

import com.starry.menu.model.ConnectionState;
import com.starry.menu.model.MenuManifest;
import com.starry.menu.model.MenuTab;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

import java.util.ArrayList;
import java.util.List;

public final class SidebarView extends ViewGroup implements SideTabView.Listener {
    public interface Listener {
        void onTabSelected(MenuTab tab);
    }

    private static final String MORE_GAMES_URL = "https://xgmfyx.cn/";

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final TextPaint brandPaint;
    private final TextPaint tagPaint;
    private final TextPaint morePaint;
    private final TextPaint measureLabelPaint;
    private final RectF logoRect = new RectF();
    private final RectF brandBox = new RectF();
    private final RectF tagRect = new RectF();
    private final RectF moreRect = new RectF();
    private final RectF moreIconRect = new RectF();
    private final RectF iconRect = new RectF();
    private final List<SideTabView> tabViews = new ArrayList<SideTabView>();
    private final String brandTitle;
    private final String moreLabel;
    private final Bitmap logo;
    private Listener listener;
    private String activeTabId = "";
    private String connectionLabel = "";
    private ConnectionState connectionState = ConnectionState.DISCONNECTED;
    private String accountTag = "";
    private boolean motionEnabled = true;
    private float phase = 0.3f;
    private ValueAnimator pulseAnim;
    private boolean showBrand;
    private boolean showMore;
    private boolean morePressed;
    private boolean compact;
    private int padH;
    private int padTop;
    private int padBottom;
    private int brandHeight;
    private int moreHeight;
    private int tabHeight;
    private int tabGap;

    public SidebarView(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        brandTitle = context.getString(R.string.menu_brand_title);
        moreLabel = context.getString(R.string.menu_more_games);
        brandPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        brandPaint.setTextSize(StarTokens.sp(context, 15f));
        brandPaint.setTypeface(StarTokens.BOLD);
        tagPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        tagPaint.setTextSize(StarTokens.sp(context, 9.5f));
        tagPaint.setTypeface(StarTokens.MEDIUM);
        morePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        morePaint.setTextSize(StarTokens.sp(context, 11.5f));
        morePaint.setTypeface(StarTokens.MEDIUM);
        measureLabelPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        measureLabelPaint.setTextSize(StarTokens.sp(context, 13f));
        measureLabelPaint.setTypeface(StarTokens.MEDIUM);
        borderPaint.setStyle(Paint.Style.STROKE);
        Bitmap decoded = null;
        try { decoded = BitmapFactory.decodeResource(context.getResources(), R.drawable.orb_icon); } catch (Throwable ignored) { }
        logo = decoded;
        setWillNotDraw(false);
        setClickable(true);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public int computePreferredWidth() {
        float labelMax = 0f;
        for (int i = 0; i < tabViews.size(); i++) {
            labelMax = Math.max(labelMax, measureLabelPaint.measureText(tabViews.get(i).tab().label()));
        }
        float tabW = dp(12f) + dp(22f) + dp(10f) + labelMax + dp(14f);
        float brandW = dp(10f) * 2f + dp(8f) * 2f + dp(28f) + dp(8f) + brandPaint.measureText(brandTitle);
        float moreW = dp(10f) * 2f + dp(10f) * 2f + dp(20f) + dp(8f) + morePaint.measureText(moreLabel);
        float width = Math.max(tabW, Math.max(brandW, moreW));
        width = Math.max(dp(116f), Math.min(dp(176f), width));
        return (int) Math.ceil(width);
    }

    public void bind(MenuManifest manifest, String activeTab, String connection, ConnectionState state,
                     String tag, boolean motion) {
        removeAllViews();
        tabViews.clear();
        for (int i = 0; i < manifest.tabs().size(); i++) {
            MenuTab tab = manifest.tabs().get(i);
            SideTabView view = new SideTabView(context, tab, AccentPalette.forKey(tab.accentKey()));
            view.setListener(this);
            view.setMotionEnabled(motion);
            addView(view);
            tabViews.add(view);
        }
        activeTabId = activeTab;
        connectionLabel = connection == null ? "" : connection;
        connectionState = state == null ? ConnectionState.DISCONNECTED : state;
        accountTag = tag == null ? "" : tag;
        motionEnabled = motion;
        for (int i = 0; i < tabViews.size(); i++) {
            tabViews.get(i).setSelected(tabViews.get(i).tab().id().equals(activeTabId), false);
        }
        requestLayout();
        invalidate();
    }

    public void setActiveTab(String tabId, boolean animate) {
        activeTabId = tabId;
        for (int i = 0; i < tabViews.size(); i++) {
            SideTabView v = tabViews.get(i);
            v.setSelected(v.tab().id().equals(tabId), animate);
        }
    }

    public void setConnection(String label, ConnectionState state) {
        connectionLabel = label == null ? "" : label;
        connectionState = state == null ? ConnectionState.DISCONNECTED : state;
        invalidate();
    }

    public void setAccountTag(String tag) {
        String safe = tag == null ? "" : tag;
        if (safe.equals(accountTag)) return;
        accountTag = safe;
        invalidate();
    }

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        for (int i = 0; i < tabViews.size(); i++) tabViews.get(i).setMotionEnabled(motion);
        if (motion) startPulse(); else stopPulse();
        invalidate();
    }

    private void startPulse() {
        if (pulseAnim != null) return;
        pulseAnim = ValueAnimator.ofFloat(0f, 1f);
        pulseAnim.setDuration(2400L);
        pulseAnim.setRepeatCount(ValueAnimator.INFINITE);
        pulseAnim.setRepeatMode(ValueAnimator.REVERSE);
        pulseAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                phase = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        pulseAnim.start();
    }

    private void stopPulse() {
        if (pulseAnim != null) { pulseAnim.cancel(); pulseAnim = null; }
        phase = 0.3f;
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        stopPulse();
    }

    @Override
    public void onTabSelected(MenuTab tab) {
        if (tab.id().equals(activeTabId)) return;
        setActiveTab(tab.id(), true);
        if (listener != null) listener.onTabSelected(tab);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        compact = height < dp(380f);
        showBrand = height >= dp(compact ? 280f : 330f);
        showMore = height >= dp(240f);
        padH = (int) dp(10f);
        padTop = (int) dp(compact ? 6f : 12f);
        padBottom = (int) dp(compact ? 6f : 10f);
        brandHeight = showBrand ? (int) dp(compact ? 54f : 72f) : 0;
        moreHeight = showMore ? (int) dp(compact ? 32f : 42f) : 0;
        int brandGap = showBrand ? (int) dp(compact ? 3f : 8f) : 0;
        int moreGap = showMore ? (int) dp(compact ? 3f : 8f) : 0;
        int n = Math.max(1, tabViews.size());
        int available = height - padTop - padBottom - brandHeight - brandGap - moreHeight - moreGap;
        int gap = (int) dp(compact ? 3f : 6f);
        int th = (int) Math.floor((available - gap * (n - 1)) / (float) n);
        th = Math.max((int) dp(44f), Math.min((int) dp(compact ? 52f : 56f), th));
        if (th * n + gap * (n - 1) > available) {
            gap = (int) dp(2f);
            th = Math.max((int) dp(42f), Math.min((int) dp(44f), (available - gap * (n - 1)) / n));
        }
        tabHeight = th;
        tabGap = gap;
        int tabWidth = Math.max(0, width - padH * 2);
        for (int i = 0; i < tabViews.size(); i++) {
            SideTabView v = tabViews.get(i);
            v.setTabHeight(tabHeight);
            v.measure(MeasureSpec.makeMeasureSpec(tabWidth, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(tabHeight, MeasureSpec.EXACTLY));
        }
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = getWidth();
        int height = getHeight();
        int y = padTop;
        if (showBrand) y += brandHeight + (int) dp(compact ? 3f : 8f);
        for (int i = 0; i < tabViews.size(); i++) {
            SideTabView v = tabViews.get(i);
            int h = v.getMeasuredHeight();
            v.layout(padH, y, width - padH, y + h);
            y += h + tabGap;
        }
        if (showMore) {
            moreRect.set(padH, height - padBottom - moreHeight, width - padH, height - padBottom);
        } else {
            moreRect.setEmpty();
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int width = getWidth();
        int height = getHeight();
        if (width <= 0 || height <= 0) return;
        // right divider line (the panel background itself is drawn by the parent)
        paint.setShader(null);
        paint.setColor(StarTokens.LINE);
        canvas.drawRect(width - dp(1f), 0f, width, height, paint);

        if (showBrand) {
            float boxH = dp(compact ? 36f : 46f);
            brandBox.set(dp(10f), padTop, width - dp(10f), padTop + boxH);
            float boxRadius = dp(compact ? 10f : 12f);
            borderPaint.setStrokeWidth(dp(1f));
            borderPaint.setColor(StarTokens.LINE);
            canvas.drawRoundRect(brandBox, boxRadius, boxRadius, borderPaint);
            float logoSize = dp(compact ? 24f : 28f);
            float logoPad = dp(compact ? 6f : 8f);
            logoRect.set(brandBox.left + logoPad, brandBox.centerY() - logoSize / 2f,
                    brandBox.left + logoPad + logoSize, brandBox.centerY() + logoSize / 2f);
            if (logo != null && !logo.isRecycled()) {
                canvas.drawBitmap(logo, null, logoRect, bitmapPaint);
            } else {
                iconRect.set(logoRect.left + dp(4f), logoRect.top + dp(4f), logoRect.right - dp(4f), logoRect.bottom - dp(4f));
                StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
            }
            float tx = logoRect.right + dp(compact ? 6f : 8f);
            float maxText = brandBox.right - tx - dp(6f);
            if (maxText > dp(16f)) {
                brandPaint.setAlpha(255);
                brandPaint.setTextSize(StarTokens.sp(context, compact ? 13.5f : 15f));
                brandPaint.setShader(new LinearGradient(tx, 0f, tx + dp(80f), 0f,
                        new int[] { 0xFFFFFFFF, 0xFFDDD6FE, 0xFFBAE6FD, 0xFFFFFFFF },
                        new float[] { 0.18f, 0.46f, 0.72f, 1f }, Shader.TileMode.CLAMP));
                CharSequence title = TextUtils.ellipsize(brandTitle, brandPaint, maxText, TextUtils.TruncateAt.END);
                float baseline = brandBox.centerY() - (brandPaint.ascent() + brandPaint.descent()) / 2f;
                canvas.drawText(title, 0, title.length(), tx, baseline, brandPaint);
                brandPaint.setShader(null);
            }
            if (!accountTag.isEmpty()) {
                float tagTop = brandBox.bottom + dp(compact ? 3f : 6f);
                float tagH = dp(compact ? 15f : 19f);
                tagPaint.setTextSize(StarTokens.sp(context, compact ? 8.5f : 9.5f));
                float tagTextW = tagPaint.measureText(accountTag);
                float maxTagW = Math.max(dp(20f), width - dp(10f) - tx - dp(10f));
                CharSequence tag = TextUtils.ellipsize(accountTag, tagPaint, Math.max(dp(20f), maxTagW - dp(12f)), TextUtils.TruncateAt.END);
                float tagW = Math.min(maxTagW, tagPaint.measureText(tag, 0, tag.length()) + dp(12f));
                tagRect.set(tx, tagTop, tx + tagW, tagTop + tagH);
                float tagRadius = tagH / 2f;
                paint.setShader(null);
                paint.setColor(StarTokens.alpha(StarTokens.BRAND, 0.18f));
                canvas.drawRoundRect(tagRect, tagRadius, tagRadius, paint);
                borderPaint.setColor(StarTokens.alpha(StarTokens.BRAND_SOFT, 0.38f));
                canvas.drawRoundRect(tagRect, tagRadius, tagRadius, borderPaint);
                tagPaint.setColor(StarTokens.BRAND_PALE);
                float tagBaseline = tagRect.centerY() - (tagPaint.ascent() + tagPaint.descent()) / 2f;
                canvas.drawText(tag, 0, tag.length(), tagRect.left + dp(6f), tagBaseline - (compact ? dp(0.5f) : 0f), tagPaint);
            }
        }

        if (showMore && !moreRect.isEmpty()) {
            float radius = dp(12f);
            paint.setShader(null);
            paint.setColor(morePressed ? StarTokens.alpha(StarTokens.BRAND, 0.20f) : 0x00000000);
            canvas.drawRoundRect(moreRect, radius, radius, paint);
            borderPaint.setStrokeWidth(dp(1f));
            borderPaint.setColor(morePressed ? StarTokens.alpha(StarTokens.BRAND_SOFT, 0.55f) : StarTokens.LINE);
            canvas.drawRoundRect(moreRect, radius, radius, borderPaint);
            float iconSize = dp(compact ? 16f : 20f);
            float iconLeft = moreRect.left + dp(compact ? 8f : 10f);
            moreIconRect.set(iconLeft, moreRect.centerY() - iconSize / 2f, iconLeft + iconSize, moreRect.centerY() + iconSize / 2f);
            if (logo != null && !logo.isRecycled()) {
                canvas.drawBitmap(logo, null, moreIconRect, bitmapPaint);
            } else {
                iconRect.set(moreIconRect.left + dp(3f), moreIconRect.top + dp(3f), moreIconRect.right - dp(3f), moreIconRect.bottom - dp(3f));
                StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
            }
            float tx = moreIconRect.right + dp(compact ? 6f : 8f);
            float maxText = moreRect.right - tx - dp(6f);
            morePaint.setTextSize(StarTokens.sp(context, compact ? 10.5f : 11.5f));
            morePaint.setColor(StarTokens.INK_SOFT);
            CharSequence label = TextUtils.ellipsize(moreLabel, morePaint, Math.max(dp(20f), maxText), TextUtils.TruncateAt.END);
            float baseline = moreRect.centerY() - (morePaint.ascent() + morePaint.descent()) / 2f;
            canvas.drawText(label, 0, label.length(), tx, baseline, morePaint);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        boolean inMore = showMore && !moreRect.isEmpty()
                && event.getX() >= moreRect.left && event.getX() <= moreRect.right
                && event.getY() >= moreRect.top && event.getY() <= moreRect.bottom;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                if (inMore) { morePressed = true; invalidate(); return true; }
                return false;
            case MotionEvent.ACTION_MOVE:
                if (morePressed) {
                    if (!inMore) { morePressed = false; invalidate(); }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_UP:
                if (morePressed) {
                    morePressed = false;
                    invalidate();
                    if (inMore) { performClick(); openMoreGames(); }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_CANCEL:
                if (morePressed) { morePressed = false; invalidate(); return true; }
                return false;
            default:
                return super.onTouchEvent(event);
        }
    }

    private void openMoreGames() {
        try {
            Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(MORE_GAMES_URL));
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            context.startActivity(intent);
        } catch (Throwable ignored) {
        }
    }
}
