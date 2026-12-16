package com.starry.menu.ui.view;

import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.Build;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.ActionTone;
import com.starry.menu.model.ConfirmSpec;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.theme.StarTokens;

public final class ConfirmDialog extends ViewGroup {
    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint;
    private final TextPaint textPaint;
    private final RectF cardRect = new RectF();
    private final RectF iconTile = new RectF();
    private final RectF iconRect = new RectF();
    private final GlassButton cancelButton;
    private final GlassButton confirmButton;
    private String title = "";
    private String text = "";
    private boolean danger;
    private StaticLayout textLayout;
    private boolean showing;
    private boolean motionEnabled = true;
    private Runnable onConfirm;
    private ValueAnimator anim;
    private boolean downOutside;
    private int safeTop, safeBottom;

    public ConfirmDialog(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        setWillNotDraw(false);
        setVisibility(GONE);
        titlePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        titlePaint.setColor(0xFFFFFFFF);
        titlePaint.setTextSize(StarTokens.sp(context, 18f));
        titlePaint.setTypeface(StarTokens.BOLD);
        textPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        textPaint.setColor(StarTokens.INK_2);
        textPaint.setTextSize(StarTokens.sp(context, 12f));
        textPaint.setTypeface(StarTokens.SANS);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
        cancelButton = new GlassButton(context);
        cancelButton.setTone(ActionTone.GHOST);
        cancelButton.setLabel(context.getString(R.string.menu_cancel));
        cancelButton.setListener(new GlassButton.Listener() {
            @Override
            public void onClick(GlassButton button) {
                dismiss(false);
            }
        });
        confirmButton = new GlassButton(context);
        confirmButton.setListener(new GlassButton.Listener() {
            @Override
            public void onClick(GlassButton button) {
                dismiss(true);
            }
        });
        addView(cancelButton);
        addView(confirmButton);
    }

    private float dp(float v) { return v * density; }

    public void setSafeInsets(int top, int bottom) {
        safeTop = top;
        safeBottom = bottom;
        requestLayout();
    }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
    }

    public boolean isShowing() { return showing; }

    public void show(ConfirmSpec spec, String defaultTitle, String defaultButton, Runnable confirmAction) {
        if (spec == null) return;
        title = spec.title() == null || spec.title().isEmpty() ? defaultTitle : spec.title();
        text = spec.text() == null ? "" : spec.text();
        danger = spec.danger();
        String confirmLabel = spec.confirmLabel() == null || spec.confirmLabel().isEmpty()
                ? defaultButton : spec.confirmLabel();
        cancelButton.setLabel(context.getString(R.string.menu_cancel));
        confirmButton.setLabel(confirmLabel);
        confirmButton.setTone(danger ? ActionTone.DANGER : ActionTone.PRIMARY);
        cancelButton.setBusy(false);
        confirmButton.setBusy(false);
        cancelButton.setInteractive(true);
        confirmButton.setInteractive(true);
        onConfirm = confirmAction;
        showing = true;
        textLayout = null;
        setVisibility(VISIBLE);
        requestLayout();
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
        anim.setDuration(300L);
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

    public void dismiss(boolean confirmed) {
        if (!showing) return;
        showing = false;
        final Runnable action = confirmed ? onConfirm : null;
        onConfirm = null;
        if (!motionEnabled) {
            setVisibility(GONE);
            setAlpha(1f);
            setScaleX(1f);
            setScaleY(1f);
            setTranslationY(0f);
            if (action != null) action.run();
            return;
        }
        if (anim != null) { anim.cancel(); anim = null; }
        final float startAlpha = getAlpha();
        final float startScale = getScaleX();
        anim = ValueAnimator.ofFloat(1f, 0f);
        anim.setDuration(200L);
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
        if (action != null) action.run();
    }

    public boolean handleBack() {
        if (!showing) return false;
        dismiss(false);
        return true;
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        if (anim != null) { anim.cancel(); anim = null; }
    }

    private void buildTextLayout(int width) {
        if (text == null || text.isEmpty()) {
            textLayout = null;
            return;
        }
        textLayout = com.starry.menu.ui.draw.TextLayouts.build(text, textPaint, width, 0, 1.25f);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        int cardW = Math.min((int) dp(340f), Math.max(0, width - (int) dp(44f)));
        int innerW = Math.max(1, cardW - (int) dp(40f));
        buildTextLayout(innerW);
        float textHeight = textLayout == null ? 0f : textLayout.getHeight();
        float titleHeight = dp(24f);
        float cardH = dp(20f) + dp(42f) + dp(14f) + titleHeight + dp(7f) + textHeight + dp(18f) + dp(44f) + dp(20f);
        float availableH = height - safeTop - safeBottom;
        float top = safeTop + Math.max(0f, (availableH - cardH) / 2f);
        float left = (width - cardW) / 2f;
        cardRect.set(left, top, left + cardW, top + cardH);
        int btnSpec = MeasureSpec.makeMeasureSpec((int) dp(150f), MeasureSpec.AT_MOST);
        int btnHSpec = MeasureSpec.makeMeasureSpec((int) dp(44f), MeasureSpec.EXACTLY);
        cancelButton.measure(btnSpec, btnHSpec);
        confirmButton.measure(btnSpec, btnHSpec);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int bottom = Math.round(cardRect.bottom - dp(20f));
        int top = bottom - (int) dp(44f);
        int right = Math.round(cardRect.right - dp(20f));
        int cw = confirmButton.getMeasuredWidth();
        int confirmLeft = right - cw;
        confirmButton.layout(confirmLeft, top, right, top + (int) dp(44f));
        int xw = cancelButton.getMeasuredWidth();
        int cancelLeft = confirmLeft - (int) dp(8f) - xw;
        cancelButton.layout(cancelLeft, top, cancelLeft + xw, top + (int) dp(44f));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (!showing) return;
        canvas.drawColor(StarTokens.alpha(0xFF040512, 0.68f));
        float radius = dp(26f);
        StarPaint.drawGlow(canvas, cardRect, radius, danger ? StarTokens.DANGER : StarTokens.BRAND, 1.1f, glowPaint);
        paint.setAlpha(255); paint.setShader(new LinearGradient(cardRect.left, cardRect.top, cardRect.right, cardRect.bottom,
                new int[] { StarTokens.alpha(0xFF4B3E96, 0.84f), StarTokens.alpha(0xFF19173E, 0.92f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setShader(null);
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.19f));
        canvas.drawRoundRect(cardRect, radius, radius, borderPaint);
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, cardRect.top, 0f, cardRect.top + dp(40f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, 0.10f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setShader(null);

        float iconSize = dp(42f);
        float iconLeft = cardRect.left + dp(20f);
        float iconTop = cardRect.top + dp(20f);
        iconTile.set(iconLeft, iconTop, iconLeft + iconSize, iconTop + iconSize);
        float tileRadius = dp(15f);
        if (danger) {
            paint.setColor(StarTokens.alpha(0xFF8D3643, 0.24f));
            borderPaint.setColor(StarTokens.alpha(StarTokens.DANGER, 0.24f));
        } else {
            paint.setColor(StarTokens.alpha(StarTokens.BRAND, 0.20f));
            borderPaint.setColor(StarTokens.alpha(StarTokens.BRAND_PALE, 0.20f));
        }
        canvas.drawRoundRect(iconTile, tileRadius, tileRadius, paint);
        canvas.drawRoundRect(iconTile, tileRadius, tileRadius, borderPaint);
        iconRect.set(iconTile.left + dp(10.5f), iconTile.top + dp(10.5f),
                iconTile.right - dp(10.5f), iconTile.bottom - dp(10.5f));
        StarIcons.draw(canvas, danger ? "alert" : "info", iconRect,
                danger ? StarTokens.DANGER_STRONG : StarTokens.BRAND_PALE, iconStroke, iconFill);

        float tx = cardRect.left + dp(20f);
        float titleTop = iconTile.bottom + dp(14f);
        CharSequence titleText = TextUtils.ellipsize(title, titlePaint, cardRect.width() - dp(40f),
                TextUtils.TruncateAt.END);
        canvas.drawText(titleText, 0, titleText.length(), tx, titleTop - titlePaint.ascent(), titlePaint);
        if (textLayout != null) {
            canvas.save();
            canvas.translate(tx, titleTop + dp(26f) + dp(7f));
            textLayout.draw(canvas);
            canvas.restore();
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!showing) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downOutside = !cardRect.contains(event.getX(), event.getY());
                return true;
            case MotionEvent.ACTION_UP:
                if (downOutside && !cardRect.contains(event.getX(), event.getY())) {
                    dismiss(false);
                }
                downOutside = false;
                return true;
            case MotionEvent.ACTION_CANCEL:
                downOutside = false;
                return true;
            default:
                return true;
        }
    }
}
