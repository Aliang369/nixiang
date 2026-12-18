package com.starry.menu.ui.view;

import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.os.Handler;
import android.os.Looper;
import android.text.InputFilter;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.LinearInterpolator;
import android.view.inputmethod.InputMethodManager;
import android.widget.ScrollView;

import com.starry.menu.model.AccountGateway;
import com.starry.menu.model.AccountResult;
import com.starry.menu.model.AccountRules;
import com.starry.menu.model.MenuOption;
import com.starry.menu.ui.AccountTexts;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.BackdropSource;
import com.starry.menu.ui.draw.BlurEngine;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.StarTokens;

import java.util.Arrays;

/** Login/register window opened from the account landing page; both modes live in one dialog. */
public final class AuthDialog extends ViewGroup {
    public interface Listener {
        void onToast(String message, boolean success);
        void onClosed();
    }

    public static final int MODE_LOGIN = 0;
    public static final int MODE_REGISTER = 1;

    private static final int BLUE = 0xFF8B5CF6;
    private static final int BLUE_BRIGHT = 0xFFC4B5FD;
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
    private final TextPaint titlePaint;
    private final TextPaint badgePaint;
    private final TextPaint subtitlePaint;
    private final RectF cardRect = new RectF();
    private final RectF closeRect = new RectF();
    private final RectF closeTouch = new RectF();
    private final RectF iconTile = new RectF();
    private final RectF iconRect = new RectF();
    private final RectF badgeRect = new RectF();
    private final SegmentedControl tabs;
    private final ScrollView scroll;
    private final FormView form;
    private final float padTop;
    private final float padH;
    private final float padBottom;
    private final float headerH;
    private final float dividerGap;
    private final float tabsGap;
    private final float tabsH;
    private final float bodyGap;
    private MenuController controller;
    private Listener listener;
    private String gameName = "";
    private int mode = MODE_LOGIN;
    private boolean showing;
    private boolean motionEnabled = true;
    private boolean closePressed;
    private boolean downOutside;
    private float cardW;
    private float cardH;
    private ValueAnimator anim;
    private final Path clipPath = new Path();
    private final Matrix borderMatrix = new Matrix();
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
    private final Runnable captureTask = new Runnable() {
        @Override
        public void run() {
            blurScheduled = false;
            captureBackdrop();
        }
    };

    public AuthDialog(Context context) {
        super(context);
        this.context = context;
        density = StarTokens.DESIGN_DENSITY;
        padTop = dp(14f);
        padH = dp(16f);
        padBottom = dp(14f);
        headerH = dp(38f);
        dividerGap = dp(7f);
        tabsGap = dp(9f);
        tabsH = dp(32f);
        bodyGap = dp(10f);
        setWillNotDraw(false);
        setVisibility(GONE);
        titlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 16f), StarTokens.BOLD);
        badgePaint = textPaint(ACCENT_TEXT, StarTokens.sp(context, 8.5f), StarTokens.MEDIUM);
        subtitlePaint = textPaint(StarTokens.alpha(0xFFB9C8DD, 0.86f), StarTokens.sp(context, 9.5f), StarTokens.SANS);
        borderPaint.setStyle(Paint.Style.STROKE);
        tabs = new SegmentedControl(context);
        tabs.setAccent(BLUE, BLUE_BRIGHT, 0x578B5CF6, 0x338B5CF6);
        tabs.setOptions(Arrays.asList(
                new MenuOption("login", context.getString(R.string.auth_tab_login)),
                new MenuOption("register", context.getString(R.string.auth_tab_register))), "login");
        tabs.setListener(new SegmentedControl.Listener() {
            @Override
            public void onSelected(SegmentedControl view, String value) {
                if (form.isBusy()) return;
                setMode("register".equals(value) ? MODE_REGISTER : MODE_LOGIN, true);
            }
        });
        scroll = new ScrollView(context);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.setHorizontalScrollBarEnabled(false);
        scroll.setOverScrollMode(OVER_SCROLL_NEVER);
        scroll.setFillViewport(false);
        scroll.setClipToPadding(false);
        form = new FormView(context);
        scroll.addView(form, new ScrollView.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
        addView(tabs);
        addView(scroll);
        form.setListener(new FormView.Listener() {
            @Override
            public void onLogin(String account, String password) {
                requestLogin(account, password);
            }

            @Override
            public void onRegister(String username, String email, String code, String password) {
                requestRegister(username, email, code, password);
            }

            @Override
            public void onSendCode(String email) {
                requestSendCode(email);
            }
        });
        setMode(MODE_LOGIN, false);
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface typeface) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(typeface);
        return p;
    }

    private float dp(float v) { return v * density; }

    public void bind(MenuController menuController, Listener dialogListener) {
        this.controller = menuController;
        this.listener = dialogListener;
        String name = menuController == null ? "" : menuController.manifest().gameName();
        gameName = name == null || name.trim().isEmpty() ? context.getString(R.string.menu_brand_title) : name;
    }

    public void setBackdropSource(BackdropSource value) {
        backdropSource = value;
        blurBitmap = null;
        scheduleBlurCapture();
    }

    public void setMotionEnabled(boolean motion) {
        motionEnabled = motion;
        form.setMotionEnabled(motion);
        tabs.setMotionEnabled(motion);
        if (!motionEnabled) stopBorderFlow();
        else if (showing) startBorderFlow();
    }

    public boolean isShowing() { return showing; }

    public int mode() { return mode; }

    public void show(int initialMode) {
        if (controller == null) return;
        form.reset();
        form.setMotionEnabled(motionEnabled);
        setMode(initialMode == MODE_REGISTER ? MODE_REGISTER : MODE_LOGIN, false);
        showing = true;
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
        setAlpha(0f);
        setScaleX(0.96f);
        setScaleY(0.96f);
        setTranslationY(dp(10f));
        if (anim != null) { anim.cancel(); anim = null; }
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
        hideKeyboard();
        form.reset();
        if (listener != null) listener.onClosed();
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

    public boolean handleBack() {
        if (!showing) return false;
        dismiss(false);
        return true;
    }

    private void hideKeyboard() {
        View focused = findFocus();
        if (focused != null) focused.clearFocus();
        InputMethodManager imm = (InputMethodManager) context.getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) {
            try { imm.hideSoftInputFromWindow(getWindowToken(), 0); } catch (Throwable ignored) { }
        }
    }

    private void setMode(int newMode, boolean animate) {
        mode = newMode == MODE_REGISTER ? MODE_REGISTER : MODE_LOGIN;
        tabs.setSelected(mode == MODE_REGISTER ? "register" : "login", animate);
        form.setMode(mode);
        post(new Runnable() {
            @Override
            public void run() { scroll.scrollTo(0, 0); }
        });
        requestLayout();
        invalidate();
    }

    private void setFormBusy(boolean busy) {
        form.setBusy(busy);
        tabs.setInteractive(!busy);
    }

    private void notifyToast(String message, boolean success) {
        if (listener != null) listener.onToast(message, success);
    }

    private void requestLogin(String account, String password) {
        if (controller == null) return;
        setFormBusy(true);
        controller.accountGateway().login(account, password, new AccountGateway.Callback() {
            @Override
            public void onResult(AccountResult result) {
                setFormBusy(false);
                if (result == null) return;
                if (result.ok()) {
                    notifyToast(result.message(), true);
                    dismiss(true);
                } else {
                    form.setError(result.message());
                }
            }
        });
    }

    private void requestRegister(String username, String email, String code, String password) {
        if (controller == null) return;
        setFormBusy(true);
        controller.accountGateway().register(username, email, code, password, new AccountGateway.Callback() {
            @Override
            public void onResult(AccountResult result) {
                setFormBusy(false);
                if (result == null) return;
                if (result.ok()) {
                    notifyToast(result.message(), true);
                    dismiss(true);
                } else {
                    form.setError(result.message());
                }
            }
        });
    }

    private void requestSendCode(String email) {
        if (controller == null) return;
        form.setSendingCode(true);
        controller.accountGateway().sendCode(email, new AccountGateway.Callback() {
            @Override
            public void onResult(AccountResult result) {
                form.setSendingCode(false);
                if (result == null) return;
                if (result.ok()) {
                    form.onCodeSent();
                    notifyToast(result.message(), true);
                } else {
                    form.setError(result.message());
                }
            }
        });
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
        form.release();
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
        if (backdropSource == null || cardRect.width() < 2f || cardRect.height() < 2f) return;
        int tw = Math.max(8, Math.round(cardRect.width() / BLUR_DOWNSCALE));
        int th = Math.max(8, Math.round(cardRect.height() / BLUR_DOWNSCALE));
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

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        float margin = dp(12f);
        cardW = Math.min(dp(392f), Math.max(0f, width - margin * 2f));
        float innerW = Math.max(1f, cardW - padH * 2f);
        form.measure(MeasureSpec.makeMeasureSpec((int) innerW, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
        float formH = form.getMeasuredHeight();
        float fixed = padTop + headerH + dividerGap + tabsGap + tabsH + bodyGap + padBottom;
        float desiredH = fixed + formH;
        float maxH = Math.max(dp(120f), height - dp(16f));
        cardH = Math.min(desiredH, maxH);
        float viewportH = Math.max(dp(30f), cardH - fixed);
        float left = (width - cardW) / 2f;
        float top = (height - cardH) / 2f;
        cardRect.set(left, top, left + cardW, top + cardH);
        tabs.measure(MeasureSpec.makeMeasureSpec((int) innerW, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec((int) tabsH, MeasureSpec.EXACTLY));
        scroll.measure(MeasureSpec.makeMeasureSpec((int) innerW, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec((int) viewportH, MeasureSpec.EXACTLY));
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (cardRect.isEmpty()) return;
        int innerW = Math.round(cardW - padH * 2f);
        int contentLeft = Math.round(cardRect.left + padH);
        int tabsTop = Math.round(cardRect.top + padTop + headerH + dividerGap + tabsGap);
        tabs.layout(contentLeft, tabsTop, contentLeft + innerW, tabsTop + Math.round(tabsH));
        int scrollTop = tabsTop + Math.round(tabsH) + Math.round(bodyGap);
        int scrollBottom = Math.round(cardRect.bottom - padBottom);
        scroll.layout(contentLeft, scrollTop, contentLeft + innerW, Math.max(scrollTop + 1, scrollBottom));
        if (attached && (blurBitmap == null
                || blurTargetW != Math.max(8, Math.round(cardRect.width() / BLUR_DOWNSCALE))
                || blurTargetH != Math.max(8, Math.round(cardRect.height() / BLUR_DOWNSCALE)))) {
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
        clipPath.addRoundRect(cardRect, radius, radius, Path.Direction.CW);
        canvas.clipPath(clipPath);
        if (blurBitmap != null && !blurBitmap.isRecycled()) {
            paint.setShader(null);
            paint.setAlpha(255);
            canvas.drawBitmap(blurBitmap, null, cardRect, bitmapPaint);
        }
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(SURFACE_COLOR, SURFACE_ALPHA));
        canvas.drawRect(cardRect, paint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(cardRect.left, cardRect.top, cardRect.right, cardRect.bottom,
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.10f), StarTokens.alpha(BLUE, 0.05f),
                        StarTokens.alpha(0xFF0A0B22, 0.18f) },
                new float[] { 0f, 0.42f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(cardRect, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        canvas.restoreToCount(save);
        StarPaint.drawGlow(canvas, cardRect, radius, accentColor, 0.9f, glowPaint);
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
            int cx = Math.round(cardRect.centerX());
            int cy = Math.round(cardRect.centerY());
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
        canvas.drawRoundRect(cardRect.left + inset, cardRect.top + inset,
                cardRect.right - inset, cardRect.bottom - inset, radius - inset, radius - inset, borderPaint);
        borderPaint.setShader(null);
        drawHeader(canvas);
    }

    private void drawHeader(Canvas canvas) {
        float cx = cardRect.left + padH + dp(17f);
        float cy = cardRect.top + padTop + headerH / 2f;
        iconTile.set(cx - dp(17f), cy - dp(17f), cx + dp(17f), cy + dp(17f));
        paint.setShader(new LinearGradient(iconTile.left, iconTile.top, iconTile.right, iconTile.bottom,
                new int[] { StarTokens.alpha(0xFF9F7BF2, 0.42f), StarTokens.alpha(0xFF5B3FB8, 0.30f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, dp(17f), paint);
        paint.setShader(null);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(BLUE_BRIGHT, 0.50f));
        canvas.drawCircle(cx, cy, dp(17f), borderPaint);
        iconRect.set(cx - dp(8.5f), cy - dp(8.5f), cx + dp(8.5f), cy + dp(8.5f));
        StarIcons.draw(canvas, "user", iconRect, 0xFFEAF4FF, iconStroke, iconFill);

        float textX = cx + dp(17f) + dp(10f);
        String title = context.getString(mode == MODE_REGISTER ? R.string.auth_title_register : R.string.auth_title_login);
        float titleTop = cardRect.top + padTop + dp(3f);
        titlePaint.setTextSize(StarTokens.sp(context, 16f));
        titlePaint.setColor(0xFFFFFFFF);
        titlePaint.setShader(null);
        float titleW = titlePaint.measureText(title);
        canvas.drawText(title, textX, titleTop - titlePaint.ascent(), titlePaint);
        float titleHeight = titlePaint.descent() - titlePaint.ascent();

        if (mode == MODE_REGISTER) {
            String badge = context.getString(R.string.auth_badge_qq);
            float badgeH = dp(16f);
            float badgeW = badgePaint.measureText(badge) + dp(14f);
            float badgeLeft = textX + titleW + dp(7f);
            float badgeTop = titleTop + dp(1.5f);
            badgeRect.set(badgeLeft, badgeTop, badgeLeft + badgeW, badgeTop + badgeH);
            paint.setShader(null);
            paint.setColor(StarTokens.alpha(0xFF8B5CF6, 0.22f));
            canvas.drawRoundRect(badgeRect, badgeH / 2f, badgeH / 2f, paint);
            borderPaint.setColor(StarTokens.alpha(0xFFC4B5FD, 0.45f));
            canvas.drawRoundRect(badgeRect, badgeH / 2f, badgeH / 2f, borderPaint);
            badgePaint.setColor(ACCENT_TEXT);
            float badgeBaseline = badgeRect.centerY() - (badgePaint.ascent() + badgePaint.descent()) / 2f;
            canvas.drawText(badge, badgeRect.left + dp(7f), badgeBaseline, badgePaint);
        }

        float subTop = titleTop + titleHeight + dp(1f);
        float maxSub = Math.max(dp(40f), cardRect.right - padH - textX);
        CharSequence sub = TextUtils.ellipsize(gameName, subtitlePaint, maxSub, TextUtils.TruncateAt.END);
        subtitlePaint.setColor(StarTokens.alpha(0xFFB9C8DD, 0.86f));
        canvas.drawText(sub, 0, sub.length(), textX, subTop - subtitlePaint.ascent(), subtitlePaint);

        float closeCx = cardRect.right - padH - dp(14f);
        float closeCy = cardRect.top + padTop + headerH / 2f;
        float closeR = dp(14f);
        closeRect.set(closeCx - closeR, closeCy - closeR, closeCx + closeR, closeCy + closeR);
        closeTouch.set(closeCx - dp(22f), closeCy - dp(22f), closeCx + dp(22f), closeCy + dp(22f));
        paint.setColor(closePressed ? StarTokens.alpha(0xFFFFFFFF, 0.14f) : StarTokens.alpha(0xFFFFFFFF, 0.05f));
        canvas.drawCircle(closeCx, closeCy, closeR, paint);
        borderPaint.setStrokeWidth(dp(1f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, closePressed ? 0.55f : 0.32f));
        canvas.drawCircle(closeCx, closeCy, closeR, borderPaint);
        iconRect.set(closeCx - dp(6.5f), closeCy - dp(6.5f), closeCx + dp(6.5f), closeCy + dp(6.5f));
        StarIcons.draw(canvas, "close", iconRect, 0xFFE8F2FF, iconStroke, iconFill);

        float dividerY = cardRect.top + padTop + headerH + dividerGap;
        float dl = cardRect.left + padH;
        float dr = cardRect.right - padH;
        paint.setShader(new LinearGradient(dl, 0f, dr, 0f,
                new int[] { 0x00DDD6FE, StarTokens.alpha(0xFFDDD6FE, 0.24f),
                        StarTokens.alpha(0xFFDDD6FE, 0.24f), 0x00DDD6FE },
                new float[] { 0f, 0.18f, 0.82f, 1f }, Shader.TileMode.CLAMP));
        canvas.drawRect(dl, dividerY, dr, dividerY + dp(1f), paint);
        paint.setShader(null);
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
                downOutside = !cardRect.contains(x, y);
                return true;
            case MotionEvent.ACTION_MOVE:
                if (closePressed && !closeTouch.contains(x, y)) {
                    closePressed = false;
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
                if (closePressed) {
                    closePressed = false;
                    invalidate();
                    if (closeTouch.contains(x, y)) {
                        performClick();
                        dismiss(true);
                    }
                    return true;
                }
                if (downOutside && !cardRect.contains(x, y)) {
                    downOutside = false;
                    dismiss(true);
                    return true;
                }
                downOutside = false;
                return true;
            case MotionEvent.ACTION_CANCEL:
                closePressed = false;
                downOutside = false;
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

    /** Form body inside the dialog's ScrollView: draws labels, rules, buttons and hosts the inputs. */
    private final class FormView extends ViewGroup {
        interface Listener {
            void onLogin(String account, String password);
            void onRegister(String username, String email, String code, String password);
            void onSendCode(String email);
        }

        private static final int INPUT_ACCOUNT = 0;
        private static final int INPUT_LOGIN_PASSWORD = 1;
        private static final int INPUT_USERNAME = 2;
        private static final int INPUT_NEW_PASSWORD = 3;
        private static final int INPUT_CONFIRM = 4;
        private static final int INPUT_EMAIL = 5;
        private static final int INPUT_CODE = 6;

        private final Paint fpaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint fborder = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final TextPaint labelPaint;
        private final TextPaint rulePaint;
        private final TextPaint errorPaint;
        private final TextPaint sendTextPaint;
        private final TextPaint primaryTextPaint;
        private final GlassInput[] inputs = new GlassInput[7];
        private final RectF[] inputRects = new RectF[7];
        private final RectF rulesRect = new RectF();
        private final RectF sendRect = new RectF();
        private final RectF primaryRect = new RectF();
        private final StaticLayout[] ruleLayouts = new StaticLayout[3];
        private final Handler handler = new Handler(Looper.getMainLooper());
        private final Runnable tick = new Runnable() {
            @Override
            public void run() {
                if (!countdownActive) return;
                countdown--;
                if (countdown <= 0) {
                    countdown = 0;
                    countdownActive = false;
                }
                invalidate();
                if (countdownActive) handler.postDelayed(this, 1000L);
            }
        };
        private Listener listener;
        private int mode = MODE_LOGIN;
        private int ruleWidth = -1;
        private float contentHeight;
        private float labelAccountTop = -1f;
        private float labelPasswordTop = -1f;
        private float errorTop = -1f;
        private String error = "";
        private boolean busy;
        private boolean sendingCode;
        private boolean countdownActive;
        private boolean codeRequested;
        private int countdown;
        private boolean sendPressed;
        private boolean primaryPressed;
        private boolean motionEnabled = true;
        private ValueAnimator spinnerAnim;
        private float spin;

        FormView(Context context) {
            super(context);
            setWillNotDraw(false);
            labelPaint = textPaint(StarTokens.alpha(0xFFDCE6F7, 0.92f), StarTokens.sp(context, 10.5f), StarTokens.MEDIUM);
            rulePaint = textPaint(StarTokens.alpha(0xFFD3DEEE, 0.80f), StarTokens.sp(context, 9.5f), StarTokens.SANS);
            errorPaint = textPaint(0xFFFFA8A8, StarTokens.sp(context, 10f), StarTokens.MEDIUM);
            sendTextPaint = textPaint(ACCENT_TEXT, StarTokens.sp(context, 10.5f), StarTokens.MEDIUM);
            primaryTextPaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 13f), StarTokens.BOLD);
            fborder.setStyle(Paint.Style.STROKE);
            for (int i = 0; i < inputRects.length; i++) inputRects[i] = new RectF();
            inputs[INPUT_ACCOUNT] = newInput(R.string.auth_hint_account, 64, 0);
            inputs[INPUT_LOGIN_PASSWORD] = newInput(R.string.auth_hint_password, 128, 1);
            inputs[INPUT_USERNAME] = newInput(R.string.auth_hint_username, 18, 0);
            inputs[INPUT_NEW_PASSWORD] = newInput(R.string.auth_hint_new_password, 128, 1);
            inputs[INPUT_CONFIRM] = newInput(R.string.auth_hint_confirm, 128, 1);
            inputs[INPUT_EMAIL] = newInput(R.string.auth_hint_email, 64, 2);
            inputs[INPUT_CODE] = newInput(R.string.auth_hint_code, 6, 3);
            for (int i = 0; i < inputs.length; i++) addView(inputs[i]);
            applyModeVisibility();
        }

        private GlassInput newInput(int hintRes, int maxLength, int kind) {
            final GlassInput input = new GlassInput(context);
            input.setFieldTextSize(11.5f);
            input.setHint(context.getString(hintRes));
            input.setMaxLength(maxLength);
            input.setFilters(new InputFilter[] { new InputFilter.LengthFilter(maxLength) });
            input.setAccent(BLUE);
            if (kind == 1) input.setPasswordInput(true);
            else if (kind == 2) input.setEmailInput();
            else if (kind == 3) input.setNumberInput();
            return input;
        }

        void setListener(Listener value) { this.listener = value; }

        void setMotionEnabled(boolean motion) {
            motionEnabled = motion;
            for (int i = 0; i < inputs.length; i++) inputs[i].setMotionEnabled(motion);
            if (!motion && spinnerAnim != null) {
                spinnerAnim.cancel();
                spinnerAnim = null;
                spin = 0f;
            } else if (motion && busy) {
                startSpinner();
            }
            invalidate();
        }

        boolean isBusy() { return busy; }

        void setMode(int newMode) {
            mode = newMode == MODE_REGISTER ? MODE_REGISTER : MODE_LOGIN;
            error = "";
            downFocus();
            applyModeVisibility();
            requestLayout();
            invalidate();
        }

        private void applyModeVisibility() {
            boolean login = mode == MODE_LOGIN;
            inputs[INPUT_ACCOUNT].setVisibility(login ? VISIBLE : GONE);
            inputs[INPUT_LOGIN_PASSWORD].setVisibility(login ? VISIBLE : GONE);
            inputs[INPUT_USERNAME].setVisibility(login ? GONE : VISIBLE);
            inputs[INPUT_NEW_PASSWORD].setVisibility(login ? GONE : VISIBLE);
            inputs[INPUT_CONFIRM].setVisibility(login ? GONE : VISIBLE);
            inputs[INPUT_EMAIL].setVisibility(login ? GONE : VISIBLE);
            inputs[INPUT_CODE].setVisibility(login ? GONE : VISIBLE);
        }

        private void downFocus() {
            View focused = findFocus();
            if (focused != null) focused.clearFocus();
        }

        void reset() {
            handler.removeCallbacks(tick);
            countdownActive = false;
            countdown = 0;
            codeRequested = false;
            sendingCode = false;
            busy = false;
            sendPressed = false;
            primaryPressed = false;
            error = "";
            stopSpinner();
            for (int i = 0; i < inputs.length; i++) {
                inputs[i].setFieldValue("");
                inputs[i].setInteractive(true);
            }
            downFocus();
            requestLayout();
            invalidate();
        }

        void release() {
            handler.removeCallbacks(tick);
            stopSpinner();
        }

        void setBusy(boolean value) {
            busy = value;
            for (int i = 0; i < inputs.length; i++) inputs[i].setInteractive(!value);
            if (value) startSpinner(); else stopSpinner();
            invalidate();
        }

        void setSendingCode(boolean value) {
            sendingCode = value;
            invalidate();
        }

        void onCodeSent() {
            codeRequested = true;
            countdownActive = true;
            countdown = 60;
            handler.removeCallbacks(tick);
            invalidate();
            handler.postDelayed(tick, 1000L);
        }

        void setError(String message) {
            error = message == null ? "" : message;
            requestLayout();
            invalidate();
        }

        private void startSpinner() {
            if (!motionEnabled || spinnerAnim != null) return;
            spinnerAnim = ValueAnimator.ofFloat(0f, 1f);
            spinnerAnim.setDuration(800L);
            spinnerAnim.setRepeatCount(ValueAnimator.INFINITE);
            spinnerAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator animation) {
                    spin = (Float) animation.getAnimatedValue();
                    invalidate();
                }
            });
            spinnerAnim.start();
        }

        private void stopSpinner() {
            if (spinnerAnim != null) {
                spinnerAnim.cancel();
                spinnerAnim = null;
            }
            spin = 0f;
        }

        @Override
        protected void onDetachedFromWindow() {
            super.onDetachedFromWindow();
            stopSpinner();
        }

        private void ensureRuleLayouts(int width) {
            if (ruleWidth == width) return;
            ruleWidth = width;
            int textWidth = Math.max(1, width - (int) dp(22f));
            ruleLayouts[0] = TextLayouts.build(context.getString(R.string.auth_rule_username), rulePaint, textWidth, 0, 1.24f);
            ruleLayouts[1] = TextLayouts.build(context.getString(R.string.auth_rule_password), rulePaint, textWidth, 0, 1.24f);
            ruleLayouts[2] = TextLayouts.build(context.getString(R.string.auth_rule_email), rulePaint, textWidth, 0, 1.24f);
        }

        private float rulesHeight() {
            float h = dp(7f) * 2f;
            for (int i = 0; i < ruleLayouts.length; i++) {
                if (ruleLayouts[i] != null) h += ruleLayouts[i].getHeight();
                if (i < ruleLayouts.length - 1) h += dp(2f);
            }
            return h;
        }

        private float labelHeight() {
            return labelPaint.descent() - labelPaint.ascent();
        }

        private float recordInput(int index, float x, float y, float w, float h, boolean measure) {
            inputRects[index].set(x, y, x + w, y + h);
            if (measure) {
                inputs[index].measure(MeasureSpec.makeMeasureSpec((int) w, MeasureSpec.EXACTLY),
                        MeasureSpec.makeMeasureSpec((int) h, MeasureSpec.EXACTLY));
            }
            return y + h;
        }

        private float computeLayout(int width, boolean measure) {
            ensureRuleLayouts(width);
            rulesRect.setEmpty();
            sendRect.setEmpty();
            labelAccountTop = -1f;
            labelPasswordTop = -1f;
            errorTop = -1f;
            float inputH = dp(34f);
            float y = 0f;
            if (mode == MODE_REGISTER) {
                float rulesH = rulesHeight();
                rulesRect.set(0f, y, width, y + rulesH);
                y += rulesH + dp(10f);
                y = recordInput(INPUT_USERNAME, 0f, y, width, inputH, measure) + dp(7f);
                y = recordInput(INPUT_NEW_PASSWORD, 0f, y, width, inputH, measure) + dp(7f);
                y = recordInput(INPUT_CONFIRM, 0f, y, width, inputH, measure) + dp(7f);
                float sendW = Math.min(dp(86f), width * 0.34f);
                float emailW = Math.max(dp(40f), width - sendW - dp(7f));
                float emailTop = y;
                recordInput(INPUT_EMAIL, 0f, emailTop, emailW, inputH, measure);
                sendRect.set(emailW + dp(7f), emailTop, width, emailTop + inputH);
                y = emailTop + inputH + dp(7f);
                y = recordInput(INPUT_CODE, 0f, y, width, inputH, measure) + dp(10f);
            } else {
                float labelH = labelHeight();
                labelAccountTop = y;
                y += labelH + dp(3f);
                y = recordInput(INPUT_ACCOUNT, 0f, y, width, inputH, measure) + dp(9f);
                labelPasswordTop = y;
                y += labelH + dp(3f);
                y = recordInput(INPUT_LOGIN_PASSWORD, 0f, y, width, inputH, measure) + dp(12f);
            }
            if (error != null && !error.isEmpty()) {
                errorTop = y;
                y += (errorPaint.descent() - errorPaint.ascent()) + dp(6f);
            }
            primaryRect.set(0f, y, width, y + dp(38f));
            y += dp(38f);
            contentHeight = y;
            return y;
        }

        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            int width = MeasureSpec.getSize(widthMeasureSpec);
            if (width <= 0) width = getResources().getDisplayMetrics().widthPixels;
            computeLayout(width, true);
            setMeasuredDimension(width, (int) Math.ceil(contentHeight));
        }

        @Override
        protected void onLayout(boolean changed, int l, int t, int r, int b) {
            for (int i = 0; i < inputs.length; i++) {
                if (inputs[i].getVisibility() == GONE) continue;
                RectF rect = inputRects[i];
                inputs[i].layout(Math.round(rect.left), Math.round(rect.top),
                        Math.round(rect.right), Math.round(rect.bottom));
            }
        }

        @Override
        protected void onDraw(Canvas canvas) {
            if (mode == MODE_REGISTER) drawRules(canvas);
            if (labelAccountTop >= 0f) {
                labelPaint.setColor(StarTokens.alpha(0xFFDCE6F7, 0.92f));
                canvas.drawText(context.getString(R.string.auth_label_account), 0f,
                        labelAccountTop - labelPaint.ascent(), labelPaint);
            }
            if (labelPasswordTop >= 0f) {
                labelPaint.setColor(StarTokens.alpha(0xFFDCE6F7, 0.92f));
                canvas.drawText(context.getString(R.string.auth_label_password), 0f,
                        labelPasswordTop - labelPaint.ascent(), labelPaint);
            }
            if (errorTop >= 0f && error != null && !error.isEmpty()) {
                errorPaint.setColor(0xFFFFA8A8);
                CharSequence line = TextUtils.ellipsize(error, errorPaint, Math.max(1f, getWidth()), TextUtils.TruncateAt.END);
                canvas.drawText(line, 0, line.length(), dp(2f), errorTop - errorPaint.ascent(), errorPaint);
            }
            if (mode == MODE_REGISTER) drawSendButton(canvas);
            drawPrimaryButton(canvas);
        }

        private void drawRules(Canvas canvas) {
            float radius = dp(12f);
            fpaint.setShader(null);
            fpaint.setAlpha(255);
            fpaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.045f));
            canvas.drawRoundRect(rulesRect, radius, radius, fpaint);
            fborder.setStrokeWidth(dp(1f));
            fborder.setColor(StarTokens.alpha(0xFFFFFFFF, 0.11f));
            canvas.drawRoundRect(rulesRect, radius, radius, fborder);
            float ty = rulesRect.top + dp(7f);
            float tx = rulesRect.left + dp(11f);
            for (int i = 0; i < ruleLayouts.length; i++) {
                StaticLayout layout = ruleLayouts[i];
                if (layout == null) continue;
                canvas.save();
                canvas.translate(tx, ty);
                layout.draw(canvas);
                canvas.restore();
                ty += layout.getHeight() + dp(2f);
            }
        }

        private boolean sendEnabled() {
            return !sendingCode && !busy && !countdownActive;
        }

        private void drawSendButton(Canvas canvas) {
            if (sendRect.isEmpty()) return;
            boolean enabled = sendEnabled();
            boolean active = sendPressed && enabled;
            float radius = dp(11f);
            fpaint.setShader(null);
            fpaint.setAlpha(255);
            fpaint.setColor(StarTokens.alpha(0xFF8B5CF6, enabled ? 0.26f : 0.12f));
            canvas.drawRoundRect(sendRect, radius, radius, fpaint);
            fpaint.setAlpha(255);
            fpaint.setShader(new LinearGradient(sendRect.left, sendRect.top, sendRect.left, sendRect.bottom,
                    new int[] { StarTokens.alpha(0xFFA78BFA, enabled ? 0.32f : 0.14f),
                            StarTokens.alpha(0xFF5B3FB8, enabled ? 0.24f : 0.10f) },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(sendRect, radius, radius, fpaint);
            fpaint.setShader(null);
            fborder.setStrokeWidth(dp(1f));
            fborder.setColor(StarTokens.alpha(BLUE_BRIGHT, active ? 0.75f : (enabled ? 0.45f : 0.22f)));
            canvas.drawRoundRect(sendRect, radius, radius, fborder);
            String label;
            if (sendingCode) label = context.getString(R.string.auth_action_sending);
            else if (countdownActive) label = context.getString(R.string.auth_action_countdown, countdown);
            else if (codeRequested) label = context.getString(R.string.auth_action_resend);
            else label = context.getString(R.string.auth_action_send_code);
            sendTextPaint.setColor(enabled ? ACCENT_TEXT : StarTokens.alpha(ACCENT_TEXT, 0.55f));
            sendTextPaint.setTextSize(StarTokens.sp(context, label.length() > 7 ? 9.5f : 10.5f));
            CharSequence text = TextUtils.ellipsize(label, sendTextPaint, Math.max(1f, sendRect.width() - dp(8f)), TextUtils.TruncateAt.END);
            float baseline = sendRect.centerY() - (sendTextPaint.descent() + sendTextPaint.ascent()) / 2f;
            float tw = sendTextPaint.measureText(text, 0, text.length());
            canvas.drawText(text, 0, text.length(), sendRect.centerX() - tw / 2f, baseline, sendTextPaint);
        }

        private void drawPrimaryButton(Canvas canvas) {
            if (primaryRect.isEmpty()) return;
            boolean active = primaryPressed && !busy;
            canvas.save();
            float scale = active && motionEnabled ? 0.98f : 1f;
            canvas.scale(scale, scale, primaryRect.centerX(), primaryRect.centerY());
            float radius = dp(13f);
            float stroke = dp(1f);
            float inset = stroke / 2f;
            fpaint.setShader(null);
            fpaint.setAlpha(255);
            fpaint.setColor(StarTokens.alpha(0xFF8B5CF6, 0.30f));
            canvas.drawRoundRect(primaryRect, radius + dp(2f), radius + dp(2f), fpaint);
            fpaint.setShader(new LinearGradient(primaryRect.left, primaryRect.top, primaryRect.left, primaryRect.bottom,
                    new int[] { active ? 0xFFBBA6FF : 0xFFA78BFA, active ? 0xFF6D4AD6 : 0xFF7A57DC, 0xFF5733A8 },
                    new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(primaryRect, radius, radius, fpaint);
            fpaint.setShader(new LinearGradient(primaryRect.left, primaryRect.top, primaryRect.left,
                    primaryRect.top + primaryRect.height() * 0.5f,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.28f), 0x00FFFFFF },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(primaryRect, radius, radius, fpaint);
            fpaint.setShader(null);
            fborder.setStrokeWidth(stroke);
            fborder.setColor(StarTokens.alpha(0xFFE9DDFF, active ? 0.90f : 0.62f));
            canvas.drawRoundRect(primaryRect.left + inset, primaryRect.top + inset,
                    primaryRect.right - inset, primaryRect.bottom - inset,
                    radius - inset, radius - inset, fborder);
            String label = busy ? context.getString(R.string.menu_processing)
                    : context.getString(mode == MODE_REGISTER ? R.string.auth_action_register : R.string.auth_action_login);
            primaryTextPaint.setColor(0xFFFFFFFF);
            primaryTextPaint.setTextSize(StarTokens.sp(context, 13f));
            float tw = primaryTextPaint.measureText(label);
            float spinSpace = busy ? dp(17f) : 0f;
            float startX = primaryRect.centerX() - (tw + spinSpace) / 2f;
            float cy = primaryRect.centerY();
            if (busy) {
                float r = dp(5.5f);
                float scx = startX + r;
                fpaint.setStyle(Paint.Style.STROKE);
                fpaint.setStrokeWidth(dp(1.6f));
                fpaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.30f));
                canvas.drawCircle(scx, cy, r, fpaint);
                fpaint.setColor(0xFFFFFFFF);
                canvas.drawArc(scx - r, cy - r, scx + r, cy + r, spin * 360f - 90f, 110f, false, fpaint);
                fpaint.setStyle(Paint.Style.FILL);
            }
            float baseline = cy - (primaryTextPaint.descent() + primaryTextPaint.ascent()) / 2f;
            primaryTextPaint.setShadowLayer(dp(2f), 0f, dp(1f), StarTokens.alpha(0xFF0A1A33, 0.45f));
            canvas.drawText(label, startX + spinSpace, baseline, primaryTextPaint);
            primaryTextPaint.clearShadowLayer();
            canvas.restore();
        }

        private void requestSendCode() {
            String email = inputs[INPUT_EMAIL].getText().toString().trim();
            String ruleError = AccountRules.validateEmail(email);
            if (ruleError != null) {
                setError(AccountTexts.errorText(context, ruleError));
                return;
            }
            if (listener != null) listener.onSendCode(email);
        }

        private void submit() {
            if (busy) return;
            if (mode == MODE_LOGIN) {
                String account = inputs[INPUT_ACCOUNT].getText().toString().trim();
                String password = inputs[INPUT_LOGIN_PASSWORD].getText().toString();
                String ruleError = AccountRules.validateAccount(account);
                if (ruleError == null) ruleError = AccountRules.validateLoginPassword(password);
                if (ruleError != null) {
                    setError(AccountTexts.errorText(context, ruleError));
                    return;
                }
                if (listener != null) listener.onLogin(account, password);
            } else {
                String username = inputs[INPUT_USERNAME].getText().toString().trim();
                String password = inputs[INPUT_NEW_PASSWORD].getText().toString();
                String confirm = inputs[INPUT_CONFIRM].getText().toString();
                String email = inputs[INPUT_EMAIL].getText().toString().trim();
                String code = inputs[INPUT_CODE].getText().toString().trim();
                String ruleError = AccountRules.validateUsername(username);
                if (ruleError == null) ruleError = AccountRules.validateNewPassword(username, password);
                if (ruleError == null) ruleError = AccountRules.validateConfirm(password, confirm);
                if (ruleError == null) ruleError = AccountRules.validateEmail(email);
                if (ruleError == null) ruleError = AccountRules.validateCode(code);
                if (ruleError != null) {
                    setError(AccountTexts.errorText(context, ruleError));
                    return;
                }
                if (listener != null) listener.onRegister(username, email, code, password);
            }
        }

        @Override
        public boolean onTouchEvent(MotionEvent event) {
            float x = event.getX();
            float y = event.getY();
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    if (mode == MODE_REGISTER && sendEnabled() && sendRect.contains(x, y)) {
                        sendPressed = true;
                        invalidate();
                        return true;
                    }
                    if (!busy && primaryRect.contains(x, y)) {
                        primaryPressed = true;
                        invalidate();
                        return true;
                    }
                    return false;
                case MotionEvent.ACTION_MOVE:
                    if (sendPressed) {
                        if (!sendRect.contains(x, y)) { sendPressed = false; invalidate(); }
                        return true;
                    }
                    if (primaryPressed) {
                        if (!primaryRect.contains(x, y)) { primaryPressed = false; invalidate(); }
                        return true;
                    }
                    return false;
                case MotionEvent.ACTION_UP:
                    if (sendPressed) {
                        sendPressed = false;
                        invalidate();
                        if (sendRect.contains(x, y)) {
                            performClick();
                            requestSendCode();
                        }
                        return true;
                    }
                    if (primaryPressed) {
                        primaryPressed = false;
                        invalidate();
                        if (primaryRect.contains(x, y)) {
                            performClick();
                            submit();
                        }
                        return true;
                    }
                    return false;
                case MotionEvent.ACTION_CANCEL:
                    if (sendPressed || primaryPressed) {
                        sendPressed = false;
                        primaryPressed = false;
                        invalidate();
                        return true;
                    }
                    return false;
                default:
                    return super.onTouchEvent(event);
            }
        }

        @Override
        public boolean performClick() {
            super.performClick();
            return true;
        }
    }
}