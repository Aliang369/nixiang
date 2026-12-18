package com.starry.menu.ui.view;

import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.LinearInterpolator;

import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.BackdropSource;
import com.starry.menu.ui.draw.BlurEngine;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.StarTokens;

/** Standalone terms window opened from the sidebar shield entry. */
public final class TermsDialog extends ViewGroup {
    public interface Listener {
        void onAgree();
        void onRefuse();
        void onOpenMoreGames();
        void onClosed();
    }

    private static final int NONE = 0;
    private static final int AGREE = 1;
    private static final int REFUSE = 2;
    private static final int DIRECT = 3;
    private static final int ACCENT = 0xFF8B5CF6;
    private static final int ACCENT_BRIGHT = 0xFFC4B5FD;
    private static final int ACCENT_TEXT = 0xFFEDE7FF;
    private static final int ACCENT_PALE = 0xFFE4DCFF;
    private static final int SURFACE_COLOR = 0xFF121431;
    private static final float SURFACE_ALPHA = 0.80f;
    private static final float BLUR_RADIUS_DP = 18f;
    private static final float BLUR_DOWNSCALE = 8f;

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final TextPaint headerTitlePaint;
    private final TextPaint headerSubtitlePaint;
    private final TextPaint panelTitlePaint;
    private final TextPaint badgePaint;
    private final TextPaint highlightPaint;
    private final TextPaint bodyPaint;
    private final TextPaint emailPaint;
    private final TextPaint agreeTextPaint;
    private final TextPaint refuseTextPaint;
    private final TextPaint moreTitlePaint;
    private final TextPaint moreBadgePaint;
    private final TextPaint directTextPaint;
    private final RectF windowRect = new RectF();
    private final RectF headerIconRect = new RectF();
    private final RectF closeRect = new RectF();
    private final RectF closeTouch = new RectF();
    private final RectF iconRect = new RectF();
    private final RectF panelRect = new RectF();
    private final RectF agreeRect = new RectF();
    private final RectF refuseRect = new RectF();
    private final RectF moreRect = new RectF();
    private final RectF moreLogoRect = new RectF();
    private final RectF directRect = new RectF();
    private final RectF directTouch = new RectF();
    private final RectF directIconRect = new RectF();
    private final RectF tmpRect = new RectF();
    private final RectF borderRect = new RectF();
    private final Path clipPath = new Path();
    private String title;
    private String subtitle;
    private final String panelTitle;
    private final String panelBadge;
    private String[] lineTexts = new String[0];
    private StaticLayout[] lineLayouts = new StaticLayout[0];
    private final String agreeLabel;
    private final String refuseLabel;
    private final String moreTitle;
    private final String moreBadge;
    private final String directLabel;
    private final Bitmap logo;
    private Listener listener;
    private boolean showing;
    private boolean motionEnabled = true;
    private boolean closePressed;
    private boolean downOutside;
    private int pressed = NONE;
    private float pressScale = 1f;
    private int viewW;
    private int viewH;
    private boolean portrait;
    private float innerPad;
    private float headerH;
    private float headerGap;
    private float contentTop;
    private float panelPad;
    private float lineTextWidth;
    private float panelHeight;
    private float panelPadHeight;
    private float lineGap = 4f;
    private int lineWidth = -1;
    private int lineSizeMode = -1;
    private ValueAnimator anim;
    private BackdropSource backdropSource;
    private Bitmap blurBitmap;
    private int blurTargetW;
    private int blurTargetH;
    private boolean blurScheduled;
    private boolean attached;
    private ValueAnimator borderFlowAnim;
    private SweepGradient borderFlowShader;
    private int flowColor0;
    private int flowColor1;
    private int flowColor2;
    private int flowColor3;
    private int flowCenterX;
    private int flowCenterY;
    private float borderPhase = 0f;
    private final Matrix borderMatrix = new Matrix();
    private final Runnable captureTask = new Runnable() {
        @Override
        public void run() {
            blurScheduled = false;
            captureBackdrop();
        }
    };

    public TermsDialog(Context context) {
        super(context);
        this.context = context;
        density = StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        setVisibility(GONE);
        headerTitlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 19f), StarTokens.BOLD);
        headerSubtitlePaint = textPaint(StarTokens.alpha(0xFFB9C8DD, 0.86f), StarTokens.sp(context, 11f), StarTokens.SANS);
        panelTitlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 17f), StarTokens.BOLD);
        badgePaint = textPaint(ACCENT_TEXT, StarTokens.sp(context, 10f), StarTokens.MEDIUM);
        highlightPaint = textPaint(0xFFF6FAFF, StarTokens.sp(context, 15f), StarTokens.MEDIUM);
        bodyPaint = textPaint(StarTokens.alpha(0xFFD3DEEE, 0.86f), StarTokens.sp(context, 14f), StarTokens.SANS);
        emailPaint = textPaint(ACCENT_BRIGHT, StarTokens.sp(context, 14.5f), StarTokens.MEDIUM);
        agreeTextPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 15.5f), StarTokens.BOLD);
        refuseTextPaint = textPaint(0xFFF3F0FF, StarTokens.sp(context, 15.5f), StarTokens.MEDIUM);
        moreTitlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 15f), StarTokens.MEDIUM);
        moreBadgePaint = textPaint(ACCENT_TEXT, StarTokens.sp(context, 9.5f), StarTokens.MEDIUM);
        directTextPaint = textPaint(ACCENT_TEXT, StarTokens.sp(context, 12.5f), StarTokens.MEDIUM);
        borderPaint.setStyle(Paint.Style.STROKE);
        panelTitle = context.getString(R.string.terms_panel_title);
        panelBadge = context.getString(R.string.terms_panel_badge);
        agreeLabel = context.getString(R.string.terms_agree);
        refuseLabel = context.getString(R.string.terms_refuse);
        moreTitle = context.getString(R.string.terms_more_title);
        moreBadge = context.getString(R.string.terms_more_badge);
        directLabel = context.getString(R.string.terms_more_direct);
        Bitmap decoded = null;
        try { decoded = BitmapFactory.decodeResource(context.getResources(), R.drawable.orb_icon); } catch (Throwable ignored) { }
        logo = decoded;
        applyContent(TermsContent.load(context));
    }

    /** 应用后台设置/本地默认的使用条款内容（动态行数）。 */
    private void applyContent(TermsContent content) {
        if (content == null) return;
        title = content.title;
        subtitle = content.subtitle;
        String[] next = new String[content.lines.size() + 2];
        next[0] = content.highlight;
        for (int i = 0; i < content.lines.size(); i++) {
            next[i + 1] = content.lines.get(i);
        }
        next[next.length - 1] = context.getString(R.string.terms_email_prefix) + content.email;
        lineTexts = next;
        lineLayouts = new StaticLayout[next.length];
        lineWidth = -1;
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface typeface) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(typeface);
        return p;
    }

    private float dp(float v) { return v * density; }

    public void bind(Listener dialogListener) {
        this.listener = dialogListener;
    }

    public void setBackdropSource(BackdropSource value) {
        backdropSource = value;
        blurBitmap = null;
        scheduleBlurCapture();
    }

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        if (!motionEnabled) stopBorderFlow();
        else if (showing) startBorderFlow();
    }

    public boolean isShowing() { return showing; }

    public void show() {
        if (showing) return;
        applyContent(TermsContent.load(context));
        showing = true;
        closePressed = false;
        downOutside = false;
        pressed = NONE;
        pressScale = 1f;
        setVisibility(VISIBLE);
        requestLayout();
        scheduleBlurCapture();
        startBorderFlow();
        if (!motionEnabled) {
            setAlpha(1f);
            setScaleX(1f);
            setScaleY(1f);
            setTranslationY(0f);
            return;
        }
        if (anim != null) { anim.cancel(); anim = null; }
        setAlpha(0f);
        setScaleX(0.96f);
        setScaleY(0.96f);
        setTranslationY(dp(10f));
        anim = ValueAnimator.ofFloat(0f, 1f);
        anim.setDuration(240L);
        anim.setInterpolator(new DecelerateInterpolator(1.6f));
        anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                float t = (Float) animation.getAnimatedValue();
                setAlpha(t);
                float s = 0.96f + 0.04f * t;
                setScaleX(s);
                setScaleY(s);
                setTranslationY((1f - t) * dp(10f));
            }
        });
        anim.start();
    }

    public void dismiss(boolean animated) {
        if (!showing) return;
        showing = false;
        stopBorderFlow();
        closePressed = false;
        downOutside = false;
        pressed = NONE;
        pressScale = 1f;
        if (!animated || !motionEnabled) {
            if (anim != null) { anim.cancel(); anim = null; }
            setAlpha(1f);
            setScaleX(1f);
            setScaleY(1f);
            setTranslationY(0f);
            setVisibility(GONE);
            return;
        }
        if (anim != null) { anim.cancel(); anim = null; }
        final float startAlpha = getAlpha();
        final float startScale = getScaleX();
        anim = ValueAnimator.ofFloat(1f, 0f);
        anim.setDuration(170L);
        anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                float t = (Float) animation.getAnimatedValue();
                setAlpha(startAlpha * t);
                float s = 0.96f + 0.04f * t;
                setScaleX(startScale * s);
                setScaleY(startScale * s);
            }
        });
        anim.addListener(new AnimatorListenerAdapter() {
            @Override
            public void onAnimationEnd(android.animation.Animator animation) {
                setVisibility(GONE);
                setAlpha(1f);
                setScaleX(1f);
                setScaleY(1f);
                setTranslationY(0f);
            }
        });
        anim.start();
    }

    public void dismissByUser() {
        if (!showing) return;
        dismiss(true);
        if (listener != null) listener.onClosed();
    }

    public boolean handleBack() {
        if (!showing) return false;
        dismiss(false);
        if (listener != null) listener.onClosed();
        return true;
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        attached = true;
        scheduleBlurCapture();
        if (showing) startBorderFlow();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        attached = false;
        removeCallbacks(captureTask);
        if (anim != null) { anim.cancel(); anim = null; }
        stopBorderFlow();
    }

    @Override
    protected void onVisibilityChanged(View changedView, int visibility) {
        super.onVisibilityChanged(changedView, visibility);
        if (visibility == VISIBLE && showing) startBorderFlow();
        else stopBorderFlow();
    }

    @Override
    protected void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        if (visibility == VISIBLE && showing) startBorderFlow();
        else stopBorderFlow();
    }

    private void startBorderFlow() {
        if (!motionEnabled || !showing || !attached || !isShown()) return;
        if (borderFlowAnim != null) return;
        borderFlowAnim = ValueAnimator.ofFloat(0f, 1f);
        borderFlowAnim.setDuration(12000L);
        borderFlowAnim.setRepeatCount(ValueAnimator.INFINITE);
        borderFlowAnim.setInterpolator(new LinearInterpolator());
        borderFlowAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                borderPhase = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        borderFlowAnim.start();
    }

    private void stopBorderFlow() {
        if (borderFlowAnim != null) {
            borderFlowAnim.cancel();
            borderFlowAnim = null;
        }
        borderPhase = 0f;
    }

    private void scheduleBlurCapture() {
        if (blurScheduled) return;
        blurScheduled = true;
        removeCallbacks(captureTask);
        post(captureTask);
    }

    private void captureBackdrop() {
        if (backdropSource == null || windowRect.width() < 2f || windowRect.height() < 2f) return;
        int tw = Math.max(8, Math.round(windowRect.width() / BLUR_DOWNSCALE));
        int th = Math.max(8, Math.round(windowRect.height() / BLUR_DOWNSCALE));
        Bitmap raw = backdropSource.capture(tw, th);
        if (raw == null) {
            blurBitmap = null;
            invalidate();
            return;
        }
        int radius = Math.max(1, Math.round(BLUR_RADIUS_DP / BLUR_DOWNSCALE * 1.5f));
        blurBitmap = BlurEngine.blur(raw, radius);
        blurTargetW = tw;
        blurTargetH = th;
        invalidate();
    }

    /** 横屏放大条款正文；竖屏保持原字号。 */
    private void applyLineTextSizes(boolean isPortrait) {
        int mode = isPortrait ? 0 : 1;
        if (lineSizeMode == mode) return;
        lineSizeMode = mode;
        highlightPaint.setTextSize(StarTokens.sp(context, isPortrait ? 15f : 19.5f));
        bodyPaint.setTextSize(StarTokens.sp(context, isPortrait ? 14f : 18f));
        emailPaint.setTextSize(StarTokens.sp(context, isPortrait ? 14.5f : 18.5f));
        lineWidth = -1;
    }

    private void buildLineLayouts(int textWidth) {
        if (lineWidth == textWidth && lineLayouts.length > 0 && lineLayouts[0] != null) return;
        lineWidth = textWidth;
        float spacing = lineSizeMode == 1 ? 1.6f : 1.42f;
        int last = lineTexts.length - 1;
        for (int i = 0; i < lineTexts.length; i++) {
            TextPaint tp = i == 0 ? highlightPaint : (i == last ? emailPaint : bodyPaint);
            lineLayouts[i] = TextLayouts.build(lineTexts[i], tp, textWidth, 0, spacing);
        }
    }

    private float linesHeight() {
        float h = 0f;
        for (int i = 0; i < lineLayouts.length; i++) {
            if (lineLayouts[i] != null) h += lineLayouts[i].getHeight();
        }
        h += dp(8f) + dp(6f);
        return h;
    }

    private void computeLayout(int width, int height) {
        viewW = width;
        viewH = height;
        portrait = height > width;
        float margin = dp(10f);
        float winW = Math.max(1f, width - margin * 2f);
        innerPad = portrait ? dp(18f) : dp(22f);
        headerH = portrait ? dp(46f) : dp(50f);
        headerGap = dp(12f);
        float contentW = Math.max(1f, winW - innerPad * 2f);
        float colGap = dp(14f);
        float rightW = portrait ? contentW : Math.max(dp(230f), contentW * 0.35f);
        float leftW = portrait ? contentW : contentW - rightW - colGap;
        panelPad = portrait ? dp(16f) : dp(18f);
        int textWidth = Math.max(1, (int) (leftW - panelPad * 2f - dp(14f)));
        applyLineTextSizes(portrait);
        buildLineLayouts(textWidth);
        lineTextWidth = textWidth;
        panelPadHeight = dp(28f);
        lineGap = portrait ? dp(10f) : dp(12f);
        float panelMinH = panelPad * 2f + panelPadHeight + lineGap + dp(1f) + lineGap + linesHeight();
        float btnH = dp(46f);
        float btnGap = dp(12f);
        float moreH = portrait ? dp(70f) : dp(80f);
        float blockGap = dp(14f);
        float winH;
        float contentH;
        if (portrait) {
            winH = innerPad * 2f + headerH + headerGap + panelMinH + blockGap + btnH * 2f + btnGap + blockGap + moreH;
            float maxH = Math.max(dp(120f), height - margin * 2f);
            if (winH > maxH) winH = maxH;
            contentH = Math.max(dp(60f), winH - innerPad * 2f - headerH - headerGap);
            panelHeight = Math.min(panelMinH, Math.max(dp(70f), contentH - (blockGap + btnH * 2f + btnGap + blockGap + moreH)));
        } else {
            winH = Math.max(dp(120f), height - margin * 2f);
            contentH = Math.max(dp(60f), winH - innerPad * 2f - headerH - headerGap);
            panelHeight = contentH;
        }
        float winLeft = (width - winW) / 2f;
        float winTop = (height - winH) / 2f;
        windowRect.set(winLeft, winTop, winLeft + winW, winTop + winH);
        contentTop = winTop + innerPad + headerH + headerGap;
        if (portrait) {
            panelRect.set(winLeft + innerPad, contentTop, winLeft + innerPad + contentW, contentTop + panelHeight);
            float y = panelRect.bottom + blockGap;
            agreeRect.set(panelRect.left, y, panelRect.right, y + btnH);
            y += btnH + btnGap;
            refuseRect.set(panelRect.left, y, panelRect.right, y + btnH);
            y += btnH + blockGap;
            moreRect.set(panelRect.left, y, panelRect.right, Math.min(y + moreH, winTop + winH - innerPad));
        } else {
            float left = winLeft + innerPad;
            panelRect.set(left, contentTop, left + leftW, contentTop + panelHeight);
            float rx = left + leftW + colGap;
            agreeRect.set(rx, contentTop, rx + rightW, contentTop + btnH);
            refuseRect.set(rx, agreeRect.bottom + btnGap, rx + rightW, agreeRect.bottom + btnGap + btnH);
            float moreBottom = contentTop + contentH;
            moreRect.set(rx, moreBottom - moreH, rx + rightW, moreBottom);
            if (moreRect.top < refuseRect.bottom + dp(6f)) {
                moreRect.top = refuseRect.bottom + dp(6f);
                moreRect.bottom = moreRect.top + moreH;
            }
        }
        float logoSize = dp(portrait ? 36f : 42f);
        headerIconRect.set(winLeft + innerPad, winTop + innerPad + (headerH - logoSize) / 2f,
                winLeft + innerPad + logoSize, winTop + innerPad + (headerH - logoSize) / 2f + logoSize);
        float closeR = dp(portrait ? 15f : 16f);
        float closeCx = winLeft + winW - innerPad - closeR;
        float closeCy = winTop + innerPad + headerH / 2f;
        closeRect.set(closeCx - closeR, closeCy - closeR, closeCx + closeR, closeCy + closeR);
        closeTouch.set(closeCx - dp(26f), closeCy - dp(26f), closeCx + dp(26f), closeCy + dp(26f));
        float directW = dp(74f);
        float directH = dp(32f);
        directRect.set(moreRect.right - dp(10f) - directW, moreRect.centerY() - directH / 2f,
                moreRect.right - dp(10f), moreRect.centerY() + directH / 2f);
        directTouch.set(directRect.left - dp(4f), directRect.top - dp(6f),
                directRect.right + dp(4f), directRect.bottom + dp(6f));
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        if (width <= 0) width = 1;
        if (height <= 0) height = 1;
        computeLayout(width, height);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        // Everything inside the dialog is drawn directly on the canvas.
        if (attached && (blurBitmap == null
                || blurTargetW != Math.max(8, Math.round(windowRect.width() / BLUR_DOWNSCALE))
                || blurTargetH != Math.max(8, Math.round(windowRect.height() / BLUR_DOWNSCALE)))) {
            scheduleBlurCapture();
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (!showing) return;
        int accentColor = StarTokens.mix(StarTokens.BRAND, StarTokens.BRAND_PALE, 0.35f);
        float radius = dp(26f);
        int save = canvas.save();
        clipPath.reset();
        clipPath.addRoundRect(windowRect, radius, radius, Path.Direction.CW);
        canvas.clipPath(clipPath);
        if (blurBitmap != null && !blurBitmap.isRecycled()) {
            bitmapPaint.setAlpha(255);
            canvas.drawBitmap(blurBitmap, null, windowRect, bitmapPaint);
        }
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(SURFACE_COLOR, SURFACE_ALPHA));
        canvas.drawRect(windowRect, paint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(windowRect.left, windowRect.top, windowRect.right, windowRect.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.10f), StarTokens.alpha(ACCENT, 0.05f),
                        StarTokens.alpha(0xFF0A0B22, 0.18f) },
                new float[] { 0f, 0.42f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(windowRect, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        canvas.restoreToCount(save);
        StarPaint.drawGlow(canvas, windowRect, radius, accentColor, 0.9f, glowPaint);
        float inset = dp(0.75f);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1.5f));
        float borderAlpha = 0.62f;
        if (motionEnabled && borderFlowAnim != null) {
            int bright = StarTokens.mix(accentColor, 0xFFFFFFFF, 0.42f);
            int cyan = StarTokens.mix(accentColor, StarTokens.AURORA_CYAN, 0.55f);
            int pink = StarTokens.mix(accentColor, StarTokens.AURORA_PINK, 0.38f);
            int c0 = StarTokens.alpha(accentColor, borderAlpha);
            int c1 = StarTokens.alpha(bright, Math.min(1f, borderAlpha + 0.12f));
            int c2 = StarTokens.alpha(cyan, Math.min(1f, borderAlpha + 0.04f));
            int c3 = StarTokens.alpha(pink, Math.max(0.16f, borderAlpha - 0.08f));
            int cx = Math.round(windowRect.centerX());
            int cy = Math.round(windowRect.centerY());
            if (borderFlowShader == null || flowColor0 != c0 || flowColor1 != c1
                    || flowColor2 != c2 || flowColor3 != c3 || flowCenterX != cx || flowCenterY != cy) {
                borderFlowShader = new SweepGradient(cx, cy,
                        new int[] { c0, c1, c2, c3, c0 },
                        new float[] { 0f, 0.28f, 0.50f, 0.76f, 1f });
                flowColor0 = c0;
                flowColor1 = c1;
                flowColor2 = c2;
                flowColor3 = c3;
                flowCenterX = cx;
                flowCenterY = cy;
            }
            borderMatrix.setRotate(borderPhase * 360f, cx, cy);
            borderFlowShader.setLocalMatrix(borderMatrix);
            borderPaint.setShader(borderFlowShader);
        } else {
            borderPaint.setShader(null);
            borderPaint.setColor(StarTokens.alpha(accentColor, borderAlpha));
        }
        canvas.drawRoundRect(windowRect.left + inset, windowRect.top + inset,
                windowRect.right - inset, windowRect.bottom - inset, radius - inset, radius - inset, borderPaint);
        borderPaint.setShader(null);
        drawHeader(canvas);
        drawPanel(canvas);
        drawButtons(canvas);
        drawMoreCard(canvas);
    }

    private void drawCircularLogo(Canvas canvas, RectF rect) {
        float cx = rect.centerX();
        float cy = rect.centerY();
        float r = rect.width() / 2f;
        paint.setShader(new LinearGradient(rect.left, rect.top, rect.right, rect.bottom,
                new int[] { StarTokens.alpha(0xFF9F7BF2, 0.45f), StarTokens.alpha(0xFF5B3FB8, 0.30f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, r, paint);
        paint.setShader(null);
        float ring = dp(1.4f);
        borderPaint.setStrokeWidth(ring);
        borderPaint.setColor(StarTokens.alpha(ACCENT_BRIGHT, 0.55f));
        canvas.drawCircle(cx, cy, r - ring / 2f, borderPaint);
        float clipR = r - ring - dp(1.2f);
        clipPath.reset();
        clipPath.addCircle(cx, cy, clipR, Path.Direction.CW);
        canvas.save();
        canvas.clipPath(clipPath);
        if (logo != null && !logo.isRecycled()) {
            tmpRect.set(cx - clipR, cy - clipR, cx + clipR, cy + clipR);
            canvas.drawBitmap(logo, null, tmpRect, bitmapPaint);
        } else {
            paint.setColor(StarTokens.alpha(0xFF6D4AD6, 0.85f));
            canvas.drawCircle(cx, cy, clipR, paint);
            iconRect.set(cx - clipR * 0.55f, cy - clipR * 0.55f, cx + clipR * 0.55f, cy + clipR * 0.55f);
            StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
        }
        canvas.restore();
    }

    private void drawHeader(Canvas canvas) {
        drawCircularLogo(canvas, headerIconRect);
        float closeCx = closeRect.centerX();
        float closeCy = closeRect.centerY();
        float closeR = closeRect.width() / 2f;
        paint.setColor(closePressed ? StarTokens.alpha(0xFFFFFFFF, 0.14f) : StarTokens.alpha(0xFFFFFFFF, 0.05f));
        canvas.drawCircle(closeCx, closeCy, closeR, paint);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, closePressed ? 0.55f : 0.32f));
        canvas.drawCircle(closeCx, closeCy, closeR, borderPaint);
        iconRect.set(closeCx - dp(6.5f), closeCy - dp(6.5f), closeCx + dp(6.5f), closeCy + dp(6.5f));
        StarIcons.draw(canvas, "close", iconRect, 0xFFE8F2FF, iconStroke, iconFill);

        float tx = headerIconRect.right + dp(12f);
        float maxTextW = Math.max(dp(40f), closeRect.left - dp(12f) - tx);
        float limitH = headerH - dp(4f);
        float titleBlockH = (headerTitlePaint.descent() - headerTitlePaint.ascent())
                + dp(3f) + (headerSubtitlePaint.descent() - headerSubtitlePaint.ascent());
        float titleTop = headerIconRect.centerY() - Math.min(titleBlockH, limitH) / 2f;
        CharSequence titleText = TextUtils.ellipsize(title, headerTitlePaint, maxTextW, TextUtils.TruncateAt.END);
        canvas.drawText(titleText, 0, titleText.length(), tx, titleTop - headerTitlePaint.ascent(), headerTitlePaint);
        float subTop = titleTop + (headerTitlePaint.descent() - headerTitlePaint.ascent()) + dp(3f);
        CharSequence subText = TextUtils.ellipsize(subtitle, headerSubtitlePaint, maxTextW, TextUtils.TruncateAt.END);
        canvas.drawText(subText, 0, subText.length(), tx, subTop - headerSubtitlePaint.ascent(), headerSubtitlePaint);

        float dividerY = windowRect.top + innerPad + headerH + headerGap / 2f;
        float dl = windowRect.left + innerPad;
        float dr = windowRect.right - innerPad;
        paint.setShader(new LinearGradient(dl, 0f, dr, 0f,
                new int[] { 0x00DDD6FE, StarTokens.alpha(0xFFDDD6FE, 0.24f),
                        StarTokens.alpha(0xFFDDD6FE, 0.24f), 0x00DDD6FE },
                new float[] { 0f, 0.18f, 0.82f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(dl, dividerY, dr, dividerY + dp(1f), paint);
        paint.setShader(null);
    }

    private void drawPanel(Canvas canvas) {
        float radius = dp(16f);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.045f));
        canvas.drawRoundRect(panelRect, radius, radius, paint);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.11f));
        canvas.drawRoundRect(panelRect, radius, radius, borderPaint);

        float pad = panelPad;
        float rowTop = panelRect.top + pad;
        float rowCy = rowTop + panelPadHeight / 2f;
        float iconSize = dp(20f);
        iconRect.set(panelRect.left + pad, rowCy - iconSize / 2f,
                panelRect.left + pad + iconSize, rowCy + iconSize / 2f);
        StarIcons.draw(canvas, "shield", iconRect, ACCENT_BRIGHT, iconStroke, iconFill);
        float titleX = iconRect.right + dp(10f);
        panelTitlePaint.setColor(0xFFFFFFFF);
        canvas.drawText(panelTitle, titleX, rowCy - (panelTitlePaint.descent() + panelTitlePaint.ascent()) / 2f, panelTitlePaint);
        float titleW = panelTitlePaint.measureText(panelTitle);
        float badgeH = dp(20f);
        float badgeW = badgePaint.measureText(panelBadge) + dp(20f);
        float badgeLeft = titleX + titleW + dp(10f);
        tmpRect.set(badgeLeft, rowCy - badgeH / 2f, badgeLeft + badgeW, rowCy + badgeH / 2f);
        paint.setColor(StarTokens.alpha(ACCENT, 0.20f));
        canvas.drawRoundRect(tmpRect, badgeH / 2f, badgeH / 2f, paint);
        borderPaint.setColor(StarTokens.alpha(ACCENT_BRIGHT, 0.36f));
        canvas.drawRoundRect(tmpRect, badgeH / 2f, badgeH / 2f, borderPaint);
        badgePaint.setColor(ACCENT_TEXT);
        float badgeBaseline = tmpRect.centerY() - (badgePaint.descent() + badgePaint.ascent()) / 2f;
        canvas.drawText(panelBadge, tmpRect.left + dp(10f), badgeBaseline, badgePaint);

        float divY = rowTop + panelPadHeight + lineGap;
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.10f));
        canvas.drawRect(panelRect.left + pad, divY, panelRect.right - pad, divY + dp(1f), paint);

        float y = divY + dp(1f) + lineGap;
        float textX = panelRect.left + pad + dp(14f);
        for (int i = 0; i < lineLayouts.length; i++) {
            StaticLayout layout = lineLayouts[i];
            if (layout == null) continue;
            if (i == 0) {
                float barH = dp(16f);
                tmpRect.set(panelRect.left + pad, y + (layout.getHeight() - barH) / 2f + dp(0.5f),
                        panelRect.left + pad + dp(4f), y + (layout.getHeight() - barH) / 2f + dp(0.5f) + barH);
                paint.setShader(new LinearGradient(0f, tmpRect.top, 0f, tmpRect.bottom,
                        new int[] { 0xFFA78BFA, ACCENT }, null, Shader.TileMode.CLAMP));
                canvas.drawRoundRect(tmpRect, dp(1.5f), dp(1.5f), paint);
                paint.setShader(null);
            }
            canvas.save();
            canvas.translate(textX, y);
            layout.draw(canvas);
            canvas.restore();
            y += layout.getHeight();
            if (i == 0) y += dp(8f);
            else if (i == lineTexts.length - 2) y += dp(6f);
        }
    }

    private void drawButtons(Canvas canvas) {
        drawActionButton(canvas, agreeRect, true, AGREE, agreeLabel, agreeTextPaint);
        drawActionButton(canvas, refuseRect, false, REFUSE, refuseLabel, refuseTextPaint);
    }

    private void drawActionButton(Canvas canvas, RectF rect, boolean primary, int state, String label, TextPaint tp) {
        boolean active = pressed == state;
        if (!active) pressScale = 1f;
        float radius = dp(15f);
        float stroke = dp(1f);
        float inset = stroke / 2f;
        borderRect.set(rect.left + inset, rect.top + inset, rect.right - inset, rect.bottom - inset);
        canvas.save();
        if (active && motionEnabled) canvas.scale(pressScale, pressScale, rect.centerX(), rect.centerY());
        paint.setShader(null);
        paint.setAlpha(255);
        if (primary) {
            paint.setColor(StarTokens.alpha(0xFF8B5CF6, 0.30f));
            canvas.drawRoundRect(rect, radius + dp(2f), radius + dp(2f), paint);
            paint.setShader(new LinearGradient(rect.left, rect.top, rect.left, rect.bottom,
                    new int[] { active ? 0xFFBBA6FF : 0xFFA78BFA, active ? 0xFF6D4AD6 : 0xFF7A57DC, 0xFF5733A8 },
                    new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(new LinearGradient(rect.left, rect.top, rect.left, rect.top + rect.height() * 0.5f,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.28f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            borderPaint.setStrokeWidth(stroke);
            borderPaint.setColor(StarTokens.alpha(0xFFE9DDFF, active ? 0.90f : 0.62f));
        } else {
            paint.setColor(StarTokens.alpha(0xFF120F2C, 0.42f));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(new LinearGradient(rect.left, rect.top, rect.left, rect.bottom,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, active ? 0.12f : 0.07f),
                            StarTokens.alpha(0xFFFFFFFF, 0.02f) },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(rect, radius, radius, paint);
            paint.setShader(null);
            borderPaint.setStrokeWidth(stroke);
            borderPaint.setColor(StarTokens.alpha(ACCENT_PALE, active ? 0.70f : 0.38f));
        }
        canvas.drawRoundRect(borderRect, radius - inset, radius - inset, borderPaint);
        float baseline = rect.centerY() - (tp.descent() + tp.ascent()) / 2f;
        float tw = tp.measureText(label);
        canvas.drawText(label, rect.centerX() - tw / 2f, baseline, tp);
        canvas.restore();
    }

    private void drawMoreCard(Canvas canvas) {
        float radius = dp(16f);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.05f));
        canvas.drawRoundRect(moreRect, radius, radius, paint);
        paint.setShader(new LinearGradient(moreRect.left, moreRect.top, moreRect.left, moreRect.top + dp(22f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.07f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(moreRect, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.13f));
        canvas.drawRoundRect(moreRect, radius, radius, borderPaint);

        float logoSize = dp(portrait ? 34f : 40f);
        moreLogoRect.set(moreRect.left + dp(14f), moreRect.centerY() - logoSize / 2f,
                moreRect.left + dp(14f) + logoSize, moreRect.centerY() + logoSize / 2f);
        drawCircularLogo(canvas, moreLogoRect);

        float tx = moreLogoRect.right + dp(10f);
        float titleBaseline = moreRect.centerY() - (moreTitlePaint.descent() + moreTitlePaint.ascent()) / 2f;
        float maxTitleW = Math.max(dp(30f), directRect.left - dp(10f) - tx);
        CharSequence titleText = TextUtils.ellipsize(moreTitle, moreTitlePaint, maxTitleW, TextUtils.TruncateAt.END);
        canvas.drawText(titleText, 0, titleText.length(), tx, titleBaseline, moreTitlePaint);
        float titleW = moreTitlePaint.measureText(titleText, 0, titleText.length());
        float badgeH = dp(18f);
        float badgeW = moreBadgePaint.measureText(moreBadge) + dp(16f);
        float badgeLeft = tx + titleW + dp(8f);
        tmpRect.set(badgeLeft, moreRect.centerY() - badgeH / 2f, badgeLeft + badgeW, moreRect.centerY() + badgeH / 2f);
        paint.setColor(StarTokens.alpha(ACCENT, 0.20f));
        canvas.drawRoundRect(tmpRect, badgeH / 2f, badgeH / 2f, paint);
        borderPaint.setColor(StarTokens.alpha(ACCENT_BRIGHT, 0.36f));
        canvas.drawRoundRect(tmpRect, badgeH / 2f, badgeH / 2f, borderPaint);
        moreBadgePaint.setColor(ACCENT_TEXT);
        float badgeBaseline = tmpRect.centerY() - (moreBadgePaint.descent() + moreBadgePaint.ascent()) / 2f;
        canvas.drawText(moreBadge, tmpRect.left + dp(8f), badgeBaseline, moreBadgePaint);

        boolean active = pressed == DIRECT;
        float dRadius = directRect.height() / 2f;
        paint.setColor(StarTokens.alpha(ACCENT, active ? 0.30f : 0.16f));
        canvas.drawRoundRect(directRect, dRadius, dRadius, paint);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(ACCENT_BRIGHT, active ? 0.75f : 0.45f));
        canvas.drawRoundRect(directRect, dRadius, dRadius, borderPaint);
        float tw = directTextPaint.measureText(directLabel);
        float iconSize = dp(12f);
        float contentW = tw + dp(4f) + iconSize;
        float startX = directRect.centerX() - contentW / 2f;
        float baseline = directRect.centerY() - (directTextPaint.descent() + directTextPaint.ascent()) / 2f;
        directTextPaint.setColor(ACCENT_TEXT);
        canvas.drawText(directLabel, startX, baseline, directTextPaint);
        directIconRect.set(startX + tw + dp(4f), directRect.centerY() - iconSize / 2f,
                startX + tw + dp(4f) + iconSize, directRect.centerY() + iconSize / 2f);
        StarIcons.draw(canvas, "chevron", directIconRect, StarTokens.alpha(ACCENT_TEXT, 0.92f), iconStroke, iconFill);
    }

    private int hitButton(float x, float y) {
        if (agreeRect.contains(x, y)) return AGREE;
        if (refuseRect.contains(x, y)) return REFUSE;
        if (directTouch.contains(x, y)) return DIRECT;
        return NONE;
    }

    private void handleAction(int which) {
        if (which == AGREE) {
            dismiss(true);
            if (listener != null) listener.onAgree();
        } else if (which == REFUSE) {
            dismiss(false);
            if (listener != null) listener.onRefuse();
        } else if (which == DIRECT) {
            if (listener != null) listener.onOpenMoreGames();
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!showing) return false;
        float x = event.getX();
        float y = event.getY();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                if (closeTouch.contains(x, y)) {
                    closePressed = true;
                    invalidate();
                    return true;
                }
                downOutside = !windowRect.contains(x, y);
                pressed = hitButton(x, y);
                if (pressed != NONE) {
                    pressScale = motionEnabled ? 0.97f : 1f;
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_MOVE:
                if (closePressed && !closeTouch.contains(x, y)) {
                    closePressed = false;
                    invalidate();
                }
                if (pressed != NONE && hitButton(x, y) != pressed) {
                    pressed = NONE;
                    pressScale = 1f;
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
                if (closePressed) {
                    closePressed = false;
                    invalidate();
                    if (closeTouch.contains(x, y)) {
                        performClick();
                        dismissByUser();
                    }
                    return true;
                }
                if (pressed != NONE) {
                    int released = pressed;
                    pressed = NONE;
                    pressScale = 1f;
                    invalidate();
                    if (hitButton(x, y) == released) {
                        performClick();
                        handleAction(released);
                    }
                    return true;
                }
                if (downOutside && !windowRect.contains(x, y)) {
                    downOutside = false;
                    dismissByUser();
                    return true;
                }
                downOutside = false;
                return true;
            case MotionEvent.ACTION_CANCEL:
                closePressed = false;
                downOutside = false;
                pressed = NONE;
                pressScale = 1f;
                invalidate();
                return true;
            default:
                return true;
        }
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }
}