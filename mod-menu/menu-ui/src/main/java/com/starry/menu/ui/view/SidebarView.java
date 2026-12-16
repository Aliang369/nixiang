package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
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

/** Fixed-width sidebar: brand box (logo + title + account tag), four tabs and a more-games button. */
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
    private final RectF logoRect = new RectF();
    private final RectF brandBox = new RectF();
    private final RectF tagRect = new RectF();
    private final RectF moreRect = new RectF();
    private final RectF moreIconRect = new RectF();
    private final RectF moreArrowRect = new RectF();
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
    private boolean morePressed;
    private float morePressScale = 1f;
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
        density = StarTokens.DESIGN_DENSITY;
        brandTitle = context.getString(R.string.menu_brand_title);
        moreLabel = context.getString(R.string.menu_more_games);
        brandPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        brandPaint.setTextSize(StarTokens.sp(context, 14.5f));
        brandPaint.setTypeface(StarTokens.BOLD);
        tagPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        tagPaint.setTextSize(StarTokens.sp(context, 9.5f));
        tagPaint.setTypeface(StarTokens.MEDIUM);
        morePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        morePaint.setTextSize(StarTokens.sp(context, 11.5f));
        morePaint.setTypeface(StarTokens.MEDIUM);
        borderPaint.setStyle(Paint.Style.STROKE);
        Bitmap decoded = null;
        try { decoded = BitmapFactory.decodeResource(context.getResources(), R.drawable.orb_icon); } catch (Throwable ignored) { }
        logo = decoded;
        setWillNotDraw(false);
        setClickable(true);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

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
        padH = (int) dp(5.5f);
        padTop = (int) dp(12f);
        padBottom = (int) dp(10f);
        brandHeight = (int) dp(52f);
        moreHeight = (int) dp(44f);
        tabHeight = (int) dp(52f);
        tabGap = (int) dp(8f);
        int brandGap = (int) dp(8f);
        int moreGap = (int) dp(8f);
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
        int y = padTop + brandHeight + (int) dp(8f);
        for (int i = 0; i < tabViews.size(); i++) {
            SideTabView v = tabViews.get(i);
            int h = v.getMeasuredHeight();
            v.layout(padH, y, width - padH, y + h);
            y += h + tabGap;
        }
        moreRect.set((int) dp(12f), height - padBottom - moreHeight, width - (int) dp(12f), height - padBottom);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int width = getWidth();
        int height = getHeight();
        if (width <= 0 || height <= 0) return;
        // right divider line
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.10f));
        canvas.drawRect(width - dp(1f), 0f, width, height, paint);

        // brand box: logo on the left, title and account tag stacked on the right
        brandBox.set(dp(12f), padTop, width - dp(12f), padTop + brandHeight);
        float boxRadius = dp(14f);
        paint.setShader(new LinearGradient(brandBox.left, brandBox.top, brandBox.right, brandBox.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.10f), StarTokens.alpha(0xFFFFFFFF, 0.04f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(brandBox, boxRadius, boxRadius, paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.16f));
        canvas.drawRoundRect(brandBox, boxRadius, boxRadius, borderPaint);
        float logoSize = dp(38f);
        float innerPad = dp(6f);
        logoRect.set(brandBox.left + innerPad, brandBox.centerY() - logoSize / 2f,
                brandBox.left + innerPad + logoSize, brandBox.centerY() + logoSize / 2f);
        paint.setAlpha(255);
        paint.setShader(new RadialGradient(logoRect.centerX(), logoRect.centerY(), logoSize * 0.9f,
                new int[] { StarTokens.alpha(StarTokens.BRAND, 0.30f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawCircle(logoRect.centerX(), logoRect.centerY(), logoSize * 0.9f, paint);
        paint.setShader(null);
        if (logo != null && !logo.isRecycled()) {
            canvas.drawBitmap(logo, null, logoRect, bitmapPaint);
        } else {
            iconRect.set(logoRect.left + dp(4f), logoRect.top + dp(4f), logoRect.right - dp(4f), logoRect.bottom - dp(4f));
            StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
        }
        float tx = logoRect.right + dp(7f);
        float maxText = brandBox.right - tx - dp(6f);
        if (maxText > dp(16f)) {
            brandPaint.setAlpha(255);
            brandPaint.setTextSize(StarTokens.sp(context, 14.5f));
            brandPaint.setShader(new LinearGradient(tx, 0f, tx + dp(72f), 0f,
                    new int[] { 0xFFFFFFFF, 0xFFDDD6FE, 0xFFBAE6FD, 0xFFFFFFFF },
                    new float[] { 0.18f, 0.46f, 0.72f, 1f }, Shader.TileMode.CLAMP));
            CharSequence title = TextUtils.ellipsize(brandTitle, brandPaint, maxText, TextUtils.TruncateAt.END);
            float titleTop = brandBox.top + dp(6.5f);
            canvas.drawText(title, 0, title.length(), tx, titleTop - brandPaint.ascent(), brandPaint);
            brandPaint.setShader(null);
            if (!accountTag.isEmpty()) {
                tagPaint.setAlpha(255);
                tagPaint.setTextSize(StarTokens.sp(context, 9.5f));
                float tagH = dp(17f);
                float tagTop = brandBox.bottom - dp(6f) - tagH;
                CharSequence tag = TextUtils.ellipsize(accountTag, tagPaint, Math.max(dp(18f), maxText - dp(12f)), TextUtils.TruncateAt.END);
                float tagW = Math.min(maxText, tagPaint.measureText(tag, 0, tag.length()) + dp(12f));
                tagRect.set(tx, tagTop, tx + tagW, tagTop + tagH);
                float tagRadius = tagH / 2f;
                paint.setShader(null);
                paint.setColor(StarTokens.alpha(StarTokens.BRAND, 0.24f));
                canvas.drawRoundRect(tagRect, tagRadius, tagRadius, paint);
                borderPaint.setColor(StarTokens.alpha(StarTokens.BRAND_SOFT, 0.5f));
                canvas.drawRoundRect(tagRect, tagRadius, tagRadius, borderPaint);
                tagPaint.setColor(StarTokens.BRAND_PALE);
                float tagBaseline = tagRect.centerY() - (tagPaint.ascent() + tagPaint.descent()) / 2f;
                canvas.drawText(tag, 0, tag.length(), tagRect.left + dp(6f), tagBaseline, tagPaint);
            }
        }

        // more-games glass button
        float radius = dp(14f);
        canvas.save();
        canvas.scale(morePressScale, morePressScale, moreRect.centerX(), moreRect.centerY());
        paint.setShader(new LinearGradient(moreRect.left, moreRect.top, moreRect.right, moreRect.bottom,
                new int[] { StarTokens.alpha(morePressed ? 0xFF8C6BFF : 0xFF7A5AF0, 0.46f),
                        StarTokens.alpha(StarTokens.AURORA_CYAN, morePressed ? 0.30f : 0.20f),
                        StarTokens.alpha(0xFFB65CD8, 0.30f) },
                new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(moreRect, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFDDD6FE, morePressed ? 0.75f : 0.44f));
        canvas.drawRoundRect(moreRect, radius, radius, borderPaint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(0f, moreRect.top, 0f, moreRect.top + dp(16f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.16f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(moreRect, radius, radius, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        float iconSize = dp(22f);
        float iconLeft = moreRect.left + dp(8f);
        moreIconRect.set(iconLeft, moreRect.centerY() - iconSize / 2f, iconLeft + iconSize, moreRect.centerY() + iconSize / 2f);
        if (logo != null && !logo.isRecycled()) {
            canvas.drawBitmap(logo, null, moreIconRect, bitmapPaint);
        } else {
            iconRect.set(moreIconRect.left + dp(3f), moreIconRect.top + dp(3f), moreIconRect.right - dp(3f), moreIconRect.bottom - dp(3f));
            StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
        }
        float mtx = moreIconRect.right + dp(7f);
        float arrowSize = dp(14f);
        float arrowLeft = moreRect.right - dp(8f) - arrowSize;
        moreArrowRect.set(arrowLeft, moreRect.centerY() - arrowSize / 2f, arrowLeft + arrowSize, moreRect.centerY() + arrowSize / 2f);
        float maxMoreText = arrowLeft - dp(4f) - mtx;
        morePaint.setTextSize(StarTokens.sp(context, 11.5f));
        morePaint.setColor(0xFFFFFFFF);
        CharSequence label = TextUtils.ellipsize(moreLabel, morePaint, Math.max(dp(20f), maxMoreText), TextUtils.TruncateAt.END);
        float baseline = moreRect.centerY() - (morePaint.ascent() + morePaint.descent()) / 2f;
        canvas.drawText(label, 0, label.length(), mtx, baseline, morePaint);
        StarIcons.draw(canvas, "chevron", moreArrowRect, StarTokens.alpha(0xFFDDD6FE, 0.92f), iconStroke, iconFill);
        canvas.restore();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        boolean inMore = !moreRect.isEmpty()
                && event.getX() >= moreRect.left && event.getX() <= moreRect.right
                && event.getY() >= moreRect.top && event.getY() <= moreRect.bottom;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                if (inMore) {
                    morePressed = true;
                    morePressScale = motionEnabled ? 0.97f : 1f;
                    invalidate();
                    return true;
                }
                return false;
            case MotionEvent.ACTION_MOVE:
                if (morePressed) {
                    if (!inMore) { morePressed = false; morePressScale = 1f; invalidate(); }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_UP:
                if (morePressed) {
                    morePressed = false;
                    morePressScale = 1f;
                    invalidate();
                    if (inMore) { performClick(); openMoreGames(); }
                    return true;
                }
                return false;
            case MotionEvent.ACTION_CANCEL:
                if (morePressed) { morePressed = false; morePressScale = 1f; invalidate(); return true; }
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
