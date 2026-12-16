package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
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
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final TextPaint brandPaint;
    private final TextPaint measureLabelPaint;
    private final TextPaint chipPaint;
    private final TextPaint versionPaint;
    private final RectF logoRect = new RectF();
    private final RectF iconRect = new RectF();
    private final List<SideTabView> tabViews = new ArrayList<SideTabView>();
    private final String brandTitle;
    private final Bitmap logo;
    private Listener listener;
    private String activeTabId = "";
    private String connectionLabel = "";
    private ConnectionState connectionState = ConnectionState.DISCONNECTED;
    private String versionLabel = "";
    private boolean motionEnabled = true;
    private float phase = 0.3f;
    private ValueAnimator pulseAnim;
    private boolean showBrand;
    private boolean showFooter;
    private int padH;
    private int padTop;
    private int padBottom;
    private int brandHeight;
    private int footerHeight;
    private int tabHeight;
    private int tabGap;

    public SidebarView(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        brandTitle = context.getString(R.string.menu_brand_title);
        brandPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        brandPaint.setTextSize(StarTokens.sp(context, 15f));
        brandPaint.setTypeface(StarTokens.BOLD);
        measureLabelPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        measureLabelPaint.setTextSize(StarTokens.sp(context, 13f));
        measureLabelPaint.setTypeface(StarTokens.MEDIUM);
        chipPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        chipPaint.setTextSize(StarTokens.sp(context, 9f));
        chipPaint.setTypeface(StarTokens.MEDIUM);
        versionPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        versionPaint.setTextSize(StarTokens.sp(context, 8.5f));
        versionPaint.setTypeface(StarTokens.SANS);
        versionPaint.setLetterSpacing(0.08f);
        versionPaint.setColor(StarTokens.alpha(StarTokens.INK_2, 0.62f));
        borderPaint.setStyle(Paint.Style.STROKE);
        Bitmap decoded = null;
        try { decoded = BitmapFactory.decodeResource(context.getResources(), R.drawable.orb_icon); } catch (Throwable ignored) { }
        logo = decoded;
        setWillNotDraw(false);
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    /** Width that fits the longest tab label next to its icon without truncation. */
    public int computePreferredWidth() {
        float labelMax = 0f;
        for (int i = 0; i < tabViews.size(); i++) {
            labelMax = Math.max(labelMax, measureLabelPaint.measureText(tabViews.get(i).tab().label()));
        }
        float tabW = dp(12f) + dp(22f) + dp(10f) + labelMax + dp(14f);
        float brandW = dp(12f) + dp(34f) + dp(8f) + brandPaint.measureText(brandTitle) + dp(12f);
        float width = Math.max(tabW, brandW);
        width = Math.max(dp(112f), Math.min(dp(168f), width));
        return (int) Math.ceil(width);
    }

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
        showBrand = height >= dp(280f);
        showFooter = height >= dp(390f);
        padH = (int) dp(10f);
        padTop = (int) dp(showBrand ? 12f : 10f);
        padBottom = (int) dp(10f);
        brandHeight = showBrand ? (int) dp(42f) : 0;
        footerHeight = showFooter ? (int) dp(32f) : 0;
        int n = Math.max(1, tabViews.size());
        int brandGap = showBrand ? (int) dp(6f) : 0;
        int available = height - padTop - padBottom - brandHeight - brandGap - footerHeight;
        int gap = (int) dp(6f);
        int th = (int) Math.floor((available - gap * (n - 1)) / (float) n);
        th = Math.max((int) dp(44f), Math.min((int) dp(56f), th));
        if (th * n + gap * (n - 1) > available) {
            gap = (int) dp(3f);
            th = Math.max((int) dp(40f), Math.min((int) dp(44f), (available - gap * (n - 1)) / n));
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
        int y = padTop + brandHeight + (showBrand ? (int) dp(6f) : 0);
        for (int i = 0; i < tabViews.size(); i++) {
            SideTabView v = tabViews.get(i);
            int h = v.getMeasuredHeight();
            v.layout(padH, y, width - padH, y + h);
            y += h + tabGap;
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int width = getWidth();
        int height = getHeight();
        if (width <= 0 || height <= 0) return;
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(0f, 0f, width, height,
                new int[] { StarTokens.alpha(0xFF362C76, 0.72f), StarTokens.alpha(0xFF10102C, 0.72f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRect(0f, 0f, width, height, paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFC4B5FD, 0.14f));
        canvas.drawLine(width - dp(0.5f), 0f, width - dp(0.5f), height, borderPaint);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.055f));
        canvas.drawRect(width - dp(1.5f), 0f, width - dp(1f), height, paint);

        if (showBrand) {
            float logoSize = dp(34f);
            float logoLeft = dp(12f);
            float logoTop = padTop + (brandHeight - logoSize) / 2f;
            logoRect.set(logoLeft, logoTop, logoLeft + logoSize, logoTop + logoSize);
            float pulse = motionEnabled ? 0.5f + 0.5f * (float) Math.sin(phase * Math.PI) : 0.5f;
            paint.setAlpha(255);
            paint.setShader(new RadialGradient(logoRect.centerX(), logoRect.centerY(), logoSize * 0.95f,
                    new int[] { StarTokens.alpha(StarTokens.BRAND, 0.26f + 0.18f * pulse), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawCircle(logoRect.centerX(), logoRect.centerY(), logoSize * 0.95f, paint);
            paint.setShader(null);
            if (logo != null && !logo.isRecycled()) {
                canvas.drawBitmap(logo, null, logoRect, bitmapPaint);
            } else {
                iconRect.set(logoRect.left + dp(6f), logoRect.top + dp(6f), logoRect.right - dp(6f), logoRect.bottom - dp(6f));
                StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
            }
            float tx = logoRect.right + dp(8f);
            float maxText = width - tx - dp(10f);
            if (maxText > dp(20f)) {
                brandPaint.setAlpha(255);
                brandPaint.setShader(new LinearGradient(tx, 0f, tx + dp(80f), 0f,
                        new int[] { 0xFFFFFFFF, 0xFFDDD6FE, 0xFFBAE6FD, 0xFFFFFFFF },
                        new float[] { 0.18f, 0.46f, 0.72f, 1f }, Shader.TileMode.CLAMP));
                CharSequence title = TextUtils.ellipsize(brandTitle, brandPaint, maxText, TextUtils.TruncateAt.END);
                float baseline = logoRect.centerY() - (brandPaint.ascent() + brandPaint.descent()) / 2f;
                canvas.drawText(title, 0, title.length(), tx, baseline, brandPaint);
                brandPaint.setShader(null);
            }
        }

        if (showFooter) {
            float footTop = height - padBottom - footerHeight;
            paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.07f));
            canvas.drawRect(dp(12f), footTop - dp(4f), width - dp(12f), footTop - dp(3f), paint);
            int dotColor = StarTokens.BRAND_SOFT;
            if (connectionState == ConnectionState.CONNECTED) dotColor = StarTokens.OK;
            else if (connectionState == ConnectionState.CONNECTING) dotColor = StarTokens.WARN;
            else if (connectionState == ConnectionState.UNAVAILABLE) dotColor = StarTokens.DANGER;
            float dotCx = dp(15f);
            float dotCy = footTop + dp(10f);
            paint.setColor(StarTokens.alpha(dotColor, 0.9f));
            canvas.drawCircle(dotCx, dotCy, dp(2.2f), paint);
            chipPaint.setColor(connectionState == ConnectionState.CONNECTED
                    ? StarTokens.alpha(0xFFBEF3D4, 0.92f) : StarTokens.alpha(0xFFDDD6FE, 0.8f));
            float maxChip = width - dp(12f) - dp(20f);
            CharSequence chip = TextUtils.ellipsize(connectionLabel, chipPaint, maxChip, TextUtils.TruncateAt.END);
            canvas.drawText(chip, 0, chip.length(), dp(21f), dotCy - (chipPaint.ascent() + chipPaint.descent()) / 2f, chipPaint);
            if (!versionLabel.isEmpty() && width >= dp(130f)) {
                canvas.drawText(versionLabel, dp(12f), footTop + dp(25f) - versionPaint.ascent(), versionPaint);
            }
        }
    }
}
