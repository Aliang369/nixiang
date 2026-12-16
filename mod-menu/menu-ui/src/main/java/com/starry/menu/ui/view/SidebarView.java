package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.TextPaint;
import android.text.TextUtils;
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

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint brandPaint;
    private final TextPaint tagPaint;
    private final TextPaint chipPaint;
    private final TextPaint versionPaint;
    private final RectF brandTile = new RectF();
    private final RectF iconRect = new RectF();
    private final List<SideTabView> tabViews = new ArrayList<SideTabView>();
    private final String brandTitle;
    private final String brandTag;
    private Listener listener;
    private String activeTabId = "";
    private String connectionLabel = "";
    private ConnectionState connectionState = ConnectionState.DISCONNECTED;
    private String versionLabel = "";
    private boolean compact;
    private boolean motionEnabled = true;
    private float brandPulse;
    private float phase = 0.3f;
    private android.animation.ValueAnimator pulseAnim;

    public SidebarView(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        brandTitle = context.getString(R.string.menu_brand_title);
        brandTag = context.getString(R.string.menu_brand_tag);
        brandPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        brandPaint.setTextSize(StarTokens.sp(context, 19f));
        brandPaint.setTypeface(StarTokens.BOLD);
        tagPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        tagPaint.setTextSize(StarTokens.sp(context, 8.5f));
        tagPaint.setTypeface(StarTokens.SANS);
        tagPaint.setLetterSpacing(0.14f);
        tagPaint.setColor(StarTokens.alpha(0xFFDDD6FE, 0.72f));
        chipPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        chipPaint.setTextSize(StarTokens.sp(context, 9f));
        chipPaint.setTypeface(StarTokens.MEDIUM);
        versionPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        versionPaint.setTextSize(StarTokens.sp(context, 8.5f));
        versionPaint.setTypeface(StarTokens.SANS);
        versionPaint.setLetterSpacing(0.08f);
        versionPaint.setColor(StarTokens.alpha(StarTokens.INK_2, 0.62f));
        borderPaint.setStyle(Paint.Style.STROKE);
        setWillNotDraw(false);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void bind(MenuManifest manifest, String activeTab, String connection, ConnectionState state, boolean motion) {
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
        versionLabel = manifest.versionLabel();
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

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        for (int i = 0; i < tabViews.size(); i++) tabViews.get(i).setMotionEnabled(motion);
        if (motion) startPulse(); else stopPulse();
        invalidate();
    }

    public void setCompact(boolean value) {
        if (compact == value) return;
        compact = value;
        for (int i = 0; i < tabViews.size(); i++) tabViews.get(i).setCompact(value);
        requestLayout();
        invalidate();
    }

    private void startPulse() {
        if (pulseAnim != null) return;
        pulseAnim = android.animation.ValueAnimator.ofFloat(0f, 1f);
        pulseAnim.setDuration(2400L);
        pulseAnim.setRepeatCount(android.animation.ValueAnimator.INFINITE);
        pulseAnim.setRepeatMode(android.animation.ValueAnimator.REVERSE);
        pulseAnim.addUpdateListener(new android.animation.ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(android.animation.ValueAnimator animation) {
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

    private float brandBlockHeight() { return compact ? dp(62f) : dp(68f); }
    private float footerHeight() { return compact ? dp(30f) : dp(42f); }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        int padH = (int) dp(compact ? 9f : 14f);
        int tabWidth = width - padH * 2;
        for (int i = 0; i < tabViews.size(); i++) {
            tabViews.get(i).measure(MeasureSpec.makeMeasureSpec(tabWidth, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec((int) dp(62f), MeasureSpec.AT_MOST));
        }
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = getWidth();
        int padH = (int) dp(compact ? 9f : 14f);
        int y = (int) dp(compact ? 14f : 18f) + (int) brandBlockHeight() + (int) dp(8f);
        int gap = (int) dp(8f);
        for (int i = 0; i < tabViews.size(); i++) {
            SideTabView v = tabViews.get(i);
            int h = v.getMeasuredHeight();
            v.layout(padH, y, width - padH, y + h);
            y += h + gap;
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int width = getWidth();
        int height = getHeight();
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, width, height,
                new int[] { StarTokens.alpha(0xFF362C76, 0.72f), StarTokens.alpha(0xFF10102C, 0.72f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRect(0f, 0f, width, height, paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFC4B5FD, 0.14f));
        canvas.drawLine(width - dp(0.5f), 0f, width - dp(0.5f), height, borderPaint);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.055f));
        canvas.drawRect(width - dp(1.5f), 0f, width - dp(1f), height, paint);

        float padTop = dp(compact ? 14f : 18f);
        float tileSize = dp(45f);
        float tileLeft = compact ? (width - tileSize) / 2f : dp(17f);
        brandTile.set(tileLeft, padTop, tileLeft + tileSize, padTop + tileSize);
        float pulse = motionEnabled ? 0.5f + 0.5f * (float) Math.sin(phase * Math.PI) : 0.5f;
        paint.setAlpha(255); paint.setShader(new RadialGradient(brandTile.centerX(), brandTile.centerY(), tileSize * 0.95f,
                new int[] { StarTokens.alpha(StarTokens.AURORA_CYAN, 0.20f + 0.18f * pulse), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawCircle(brandTile.centerX(), brandTile.centerY(), tileSize * 0.95f, paint);
        paint.setShader(null);
        float radius = dp(16f);
        paint.setAlpha(255); paint.setShader(new LinearGradient(brandTile.left, brandTile.top, brandTile.right, brandTile.bottom,
                new int[] { StarTokens.alpha(0xFFDDD6FE, 0.95f), StarTokens.alpha(StarTokens.BRAND, 0.92f),
                        StarTokens.alpha(StarTokens.AURORA_CYAN, 0.55f) },
                new float[] { 0f, 0.42f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(brandTile, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.28f));
        canvas.drawRoundRect(brandTile, radius, radius, borderPaint);
        iconRect.set(brandTile.left + dp(10.5f), brandTile.top + dp(10.5f),
                brandTile.right - dp(10.5f), brandTile.bottom - dp(10.5f));
        StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);

        if (!compact) {
            float tx = brandTile.right + dp(10f);
            float maxText = width - tx - dp(8f);
            float titleTop = padTop + dp(2f);
            brandPaint.setAlpha(255); brandPaint.setShader(new LinearGradient(tx, 0f, tx + dp(96f), 0f,
                    new int[] { 0xFFFFFFFF, 0xFFDDD6FE, 0xFFBAE6FD, 0xFFFFFFFF },
                    new float[] { 0.18f, 0.46f, 0.72f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawText(brandTitle, tx, titleTop - brandPaint.ascent(), brandPaint);
            brandPaint.setShader(null);
            CharSequence tag = TextUtils.ellipsize(brandTag, tagPaint, maxText, TextUtils.TruncateAt.END);
            canvas.drawText(tag, 0, tag.length(), tx, titleTop + dp(27f) - tagPaint.ascent(), tagPaint);
        }

        // footer
        float footTop = height - footerHeight() - dp(8f);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.07f));
        canvas.drawRect(dp(14f), footTop - dp(6f), width - dp(14f), footTop - dp(5f), paint);
        float chipLeft = compact ? dp(10f) : dp(17f);
        float chipTop = footTop + dp(2f);
        float dotCx = chipLeft + dp(5f);
        float dotCy = chipTop + dp(7f);
        int dotColor = StarTokens.BRAND_SOFT;
        if (connectionState == ConnectionState.CONNECTED) dotColor = StarTokens.OK;
        else if (connectionState == ConnectionState.CONNECTING) dotColor = StarTokens.WARN;
        else if (connectionState == ConnectionState.UNAVAILABLE) dotColor = StarTokens.DANGER;
        paint.setColor(StarTokens.alpha(dotColor, 0.9f));
        canvas.drawCircle(dotCx, dotCy, dp(2.2f), paint);
        if (compact) {
            return;
        }
        float maxChip = width - dp(17f) * 2f - dp(10f);
        chipPaint.setColor(connectionState == ConnectionState.CONNECTED ? StarTokens.alpha(0xFFBEF3D4, 0.92f) : StarTokens.alpha(0xFFDDD6FE, 0.8f));
        CharSequence chip = TextUtils.ellipsize(connectionLabel, chipPaint, maxChip, TextUtils.TruncateAt.END);
        canvas.drawText(chip, 0, chip.length(), chipLeft + dp(10f), chipTop + dp(10f) - chipPaint.ascent(), chipPaint);
        if (!versionLabel.isEmpty()) {
            canvas.drawText(versionLabel, dp(17f), height - dp(12f) - versionPaint.ascent(), versionPaint);
        }
    }
}
