package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.Build;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;

import com.starry.menu.model.ItemStatus;
import com.starry.menu.model.ItemType;
import com.starry.menu.model.MenuItem;
import com.starry.menu.model.MenuOption;
import com.starry.menu.model.MenuStateMachine;
import com.starry.menu.ui.MenuController;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.draw.StarPaint;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.AccentPalette;
import com.starry.menu.ui.theme.StarTokens;

public final class FeatureCardView extends ViewGroup {
    public interface Host {
        void onCardAction(FeatureCardView card, MenuItem item);
        void onCardFocus(FeatureCardView card, MenuItem item, boolean focused);
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint;
    private final TextPaint descPaint;
    private final TextPaint tagPaint;
    private final TextPaint statusPaint;
    private final TextPaint pillPaint;
    private final RectF cardRect = new RectF();
    private final RectF iconRect = new RectF();
    private final RectF iconTile = new RectF();
    private final RectF pillRect = new RectF();
    private final Path clipPath = new Path();
    private final Path iconTilePath = new Path();

    private MenuController controller;
    private MenuItem item;
    private AccentPalette accent = AccentPalette.VIOLET;
    private Host host;
    private View control;
    private StaticLayout descLayout;
    private int descWidth = -1;
    private boolean motionEnabled = true;
    private boolean firstBind = true;
    private boolean available = true;
    private boolean busy;
    private boolean pressed;
    private float sweep = 0f;
    private float pulse = 0f;
    private ValueAnimator sweepAnim;
    private ValueAnimator pulseAnim;
    private double sliderDisplay;
    private boolean downInside;

    public FeatureCardView(Context context) {
        super(context);
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        setWillNotDraw(false);
        titlePaint = StarTokensText.of(StarTokens.INK, StarTokens.sp(context, 13.5f), StarTokens.MEDIUM);
        descPaint = StarTokensText.of(StarTokens.alpha(0xFFCECCE4, 0.84f), StarTokens.sp(context, 11f), StarTokens.SANS);
        tagPaint = StarTokensText.of(StarTokens.BRAND_PALE, StarTokens.sp(context, 8.5f), StarTokens.MEDIUM);
        statusPaint = StarTokensText.of(StarTokens.BRAND_SOFT, StarTokens.sp(context, 9.5f), StarTokens.SANS);
        pillPaint = StarTokensText.of(StarTokens.BRAND_PALE, StarTokens.sp(context, 12.5f), StarTokens.BOLD);
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
    }

    private float dp(float v) { return v * density; }

    public void bind(MenuController menuController, MenuItem menuItem, AccentPalette palette,
                     boolean motion, Host cardHost) {
        this.controller = menuController;
        this.item = menuItem;
        this.accent = palette;
        this.motionEnabled = motion;
        this.host = cardHost;
        this.descWidth = -1;
        this.descLayout = null;
        removeAllViews();
        control = null;
        ItemType type = menuItem.type();
        if (type == ItemType.TOGGLE) {
            GlassSwitch sw = new GlassSwitch(context);
            sw.setAccent(accent.accent, accent.bright);
            sw.setMotionEnabled(motion);
            sw.setListener(new GlassSwitch.Listener() {
                @Override
                public void onToggle(GlassSwitch view) {
                    controller.requestToggle(item);
                }
            });
            control = sw;
        } else if (type == ItemType.SLIDER) {
            GlassSlider slider = new GlassSlider(context);
            slider.bind(menuItem);
            slider.setAccent(accent.accent, accent.bright);
            slider.setListener(new GlassSlider.Listener() {
                @Override
                public void onValueChanging(GlassSlider view, double value) {
                    sliderDisplay = value;
                    controller.previewSlider(item, value);
                    invalidate();
                }
                @Override
                public void onValueCommitted(GlassSlider view, double value) {
                    controller.requestSliderCommit(item, value);
                }
            });
            control = slider;
        } else if (type == ItemType.CHOICE) {
            SegmentedControl seg = new SegmentedControl(context);
            seg.setAccent(accent.accent, accent.bright, accent.glow, accent.soft);
            seg.setMotionEnabled(motion);
            seg.setOptions(menuItem.options(), String.valueOf(controller.valueOf(menuItem)));
            seg.setListener(new SegmentedControl.Listener() {
                @Override
                public void onSelected(SegmentedControl view, String value) {
                    controller.requestChoice(item, value);
                }
            });
            control = seg;
        } else if (type == ItemType.INPUT) {
            GlassInput input = new GlassInput(context);
            input.setAccent(accent.accent);
            input.setHint(menuItem.placeholder());
            input.setMaxLength(menuItem.maxLength());
            input.setFieldValue(controller.draftValue(menuItem));
            input.setListener(new GlassInput.Listener() {
                @Override
                public void onTextChanged(GlassInput view, String text) {
                    controller.updateDraft(item, text);
                }
                @Override
                public void onFocusChanged(GlassInput view, boolean focused) {
                    if (focused) controller.setFocusedInput(item.id());
                    else controller.clearFocusedInput(item.id());
                    if (host != null) host.onCardFocus(FeatureCardView.this, item, focused);
                }
            });
            control = input;
        } else if (type == ItemType.ACTION) {
            GlassButton button = new GlassButton(context);
            button.setLabel(menuItem.buttonLabel());
            button.setTone(menuItem.tone());
            button.setListener(new GlassButton.Listener() {
                @Override
                public void onClick(GlassButton view) {
                    if (host != null) host.onCardAction(FeatureCardView.this, item);
                }
            });
            control = button;
        }
        if (control != null) {
            addView(control);
        }
        sliderDisplay = valueAsDouble(controller.valueOf(menuItem));
        setContentDescription(menuItem.label() + " " + menuItem.description());
        refresh(false);
    }

    public MenuItem item() { return item; }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (control instanceof GlassSwitch) ((GlassSwitch) control).setMotionEnabled(value);
        if (control instanceof SegmentedControl) ((SegmentedControl) control).setMotionEnabled(value);
        if (!value) {
            if (sweepAnim != null) { sweepAnim.cancel(); sweepAnim = null; }
            sweep = 0f;
            pressed = false;
            if (pulseAnim != null) { pulseAnim.cancel(); pulseAnim = null; }
            pulse = 0f;
        }
        invalidate();
    }

    public void refresh(boolean animate) {
        if (controller == null || item == null) return;
        available = controller.isAvailable(item);
        busy = controller.isBusy(item.id());
        Object value = controller.valueOf(item);
        if (item.type() == ItemType.TOGGLE && control instanceof GlassSwitch) {
            GlassSwitch sw = (GlassSwitch) control;
            sw.setChecked(Boolean.TRUE.equals(value), animate && !firstBind);
            sw.setBusy(busy);
            sw.setInteractive(available);
        } else if (item.type() == ItemType.SLIDER && control instanceof GlassSlider) {
            GlassSlider slider = (GlassSlider) control;
            double v = valueAsDouble(value);
            if (!controller.isBusy(item.id())) {
                slider.setValue(v, false);
                sliderDisplay = v;
            }
            slider.setBusy(busy);
            slider.setInteractive(available);
        } else if (item.type() == ItemType.CHOICE && control instanceof SegmentedControl) {
            SegmentedControl seg = (SegmentedControl) control;
            seg.setSelected(String.valueOf(value), animate && !firstBind);
            seg.setBusy(busy);
            seg.setInteractive(available);
        } else if (item.type() == ItemType.INPUT && control instanceof GlassInput) {
            GlassInput input = (GlassInput) control;
            input.setInteractive(available);
            if (!input.isFocused()) {
                input.setFieldValue(controller.draftValue(item));
            }
        } else if (item.type() == ItemType.ACTION && control instanceof GlassButton) {
            GlassButton button = (GlassButton) control;
            button.setBusy(busy);
            button.setInteractive(available);
        }
        if (busy && motionEnabled) {
            startPulse();
        } else {
            stopPulse();
        }
        firstBind = false;
        invalidate();
    }

    private void startPulse() {
        if (pulseAnim != null) return;
        pulseAnim = ValueAnimator.ofFloat(0f, 1f);
        pulseAnim.setDuration(1100L);
        pulseAnim.setRepeatCount(ValueAnimator.INFINITE);
        pulseAnim.setRepeatMode(ValueAnimator.REVERSE);
        pulseAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                pulse = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        pulseAnim.start();
    }

    private void stopPulse() {
        if (pulseAnim != null) {
            pulseAnim.cancel();
            pulseAnim = null;
        }
        pulse = 0f;
    }

    private double valueAsDouble(Object value) {
        if (value instanceof Number) return ((Number) value).doubleValue();
        if (item != null) {
            try { return Double.parseDouble(String.valueOf(value)); } catch (RuntimeException e) { return item.min(); }
        }
        return 0d;
    }

    private boolean isActive() {
        if (item == null) return false;
        Object value = controller.valueOf(item);
        if (item.type() == ItemType.TOGGLE) return Boolean.TRUE.equals(value);
        if (item.type() == ItemType.SLIDER) return valueAsDouble(value) > item.min();
        return false;
    }

    private String statusText() {
        if (item == null) return null;
        if (busy) return context.getString(R.string.menu_waiting_receipt);
        if (controller.statusOf(item.id()) == ItemStatus.ERROR) {
            return context.getString(R.string.menu_retry_error);
        }
        if (!available) {
            return item.unavailableReason() == null || item.unavailableReason().isEmpty()
                    ? context.getString(R.string.menu_unavailable) : item.unavailableReason();
        }
        return null;
    }

    private boolean isStatusError() {
        return controller != null && item != null && !busy
                && controller.statusOf(item.id()) == ItemStatus.ERROR;
    }

    private boolean isStatusUnavailable() {
        return !busy && !available;
    }

    private String tagText() {
        if (item == null) return null;
        if (item.type() == ItemType.NOTE) {
            return item.badge() == null || item.badge().isEmpty() ? null : item.badge();
        }
        if (item.tag() != null && !item.tag().isEmpty()) return item.tag();
        if (!available && (item.badge() == null || item.badge().isEmpty())) {
            return context.getString(R.string.menu_unavailable);
        }
        return item.badge();
    }

    private boolean tagMuted() {
        return item != null && (item.type() == ItemType.NOTE || (!available && (item.tag() == null || item.tag().isEmpty())));
    }

    private boolean isRowLayout() {
        ItemType type = item.type();
        return type == ItemType.TOGGLE || type == ItemType.ACTION || type == ItemType.NOTE;
    }

    private float textLeft() {
        return dp(12f) + dp(41f) + dp(11f);
    }

    private int textWidthFor(int width) {
        float right = width - dp(12f);
        if (isRowLayout() && control != null) {
            int controlWidth = control.getMeasuredWidth();
            right -= controlWidth + dp(10f);
        } else if (item.type() == ItemType.SLIDER) {
            right -= dp(62f) + dp(8f);
        }
        return Math.max((int) dp(60f), (int) (right - textLeft()));
    }

    private void ensureDescLayout(int width) {
        int textWidth = textWidthFor(width);
        if (textWidth == descWidth && descLayout != null) return;
        descWidth = textWidth;
        CharSequence text = item == null || item.description() == null ? "" : item.description();
        if (text.length() == 0) {
            descLayout = null;
            return;
        }
        descLayout = TextLayouts.build(text, descPaint, textWidth, 2, 1.18f);
    }

    private float statusHeight() {
        return statusText() == null ? 0f : dp(15f);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (item == null) {
            setMeasuredDimension(width, (int) dp(64f));
            return;
        }
        if (isRowLayout() && control != null) {
            int cwSpec = MeasureSpec.makeMeasureSpec(Math.max(0, width - (int) (textLeft() + dp(12f))),
                    MeasureSpec.AT_MOST);
            int chSpec = MeasureSpec.makeMeasureSpec((int) dp(44f), MeasureSpec.AT_MOST);
            control.measure(cwSpec, chSpec);
        }
        ensureDescLayout(width);
        float descHeight = descLayout == null ? 0f : descLayout.getHeight();
        float textHeight = dp(18f) + (descHeight > 0 ? dp(3f) + descHeight : 0f) + statusHeight();
        if (isRowLayout()) {
            float rowHeight = Math.max(dp(41f), Math.max(textHeight, dp(44f)));
            int height = (int) Math.ceil(dp(11f) * 2f + rowHeight);
            setMeasuredDimension(width, Math.max(height, (int) dp(64f)));
        } else {
            float headerHeight = Math.max(dp(41f), textHeight);
            int controlHeight = (int) dp(44f);
            if (control != null) {
                control.measure(MeasureSpec.makeMeasureSpec(width - (int) dp(24f), MeasureSpec.EXACTLY),
                        MeasureSpec.makeMeasureSpec(controlHeight, MeasureSpec.EXACTLY));
            }
            int height = (int) Math.ceil(dp(13f) + headerHeight + dp(10f) + controlHeight + dp(12f));
            setMeasuredDimension(width, height);
        }
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (item == null || control == null) return;
        int width = getWidth();
        int height = getHeight();
        if (isRowLayout()) {
            int cw = control.getMeasuredWidth();
            int ch = control.getMeasuredHeight();
            int left = width - (int) dp(12f) - cw;
            int top = (height - ch) / 2;
            control.layout(left, top, left + cw, top + ch);
        } else {
            float descHeight = descLayout == null ? 0f : descLayout.getHeight();
            float textHeight = dp(18f) + (descHeight > 0 ? dp(3f) + descHeight : 0f) + statusHeight();
            float headerHeight = Math.max(dp(41f), textHeight);
            int left = (int) dp(12f);
            int top = (int) Math.ceil(dp(13f) + headerHeight + dp(10f));
            control.layout(left, top, left + control.getMeasuredWidth(), top + control.getMeasuredHeight());
        }
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        if (ev.getActionMasked() == MotionEvent.ACTION_DOWN) {
            startSweep();
        }
        return super.dispatchTouchEvent(ev);
    }

    private void startSweep() {
        if (!motionEnabled) return;
        if (sweepAnim != null) sweepAnim.cancel();
        sweepAnim = ValueAnimator.ofFloat(0f, 1f);
        sweepAnim.setDuration(620L);
        sweepAnim.setInterpolator(new DecelerateInterpolator(1.4f));
        sweepAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                sweep = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        sweepAnim.start();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (item == null || !available || busy) return false;
        boolean clickable = item.type() == ItemType.TOGGLE || item.type() == ItemType.ACTION;
        if (!clickable) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downInside = true;
                pressed = true;
                invalidate();
                return true;
            case MotionEvent.ACTION_MOVE:
                boolean inside = event.getX() >= 0 && event.getX() <= getWidth()
                        && event.getY() >= 0 && event.getY() <= getHeight();
                if (pressed != inside) { pressed = inside; invalidate(); }
                return true;
            case MotionEvent.ACTION_UP:
                boolean click = downInside && pressed;
                downInside = false;
                pressed = false;
                invalidate();
                if (click) performClick();
                return true;
            case MotionEvent.ACTION_CANCEL:
                downInside = false;
                pressed = false;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    @Override
    public boolean performClick() {
        super.performClick();
        if (item == null || !available || busy) return false;
        if (item.type() == ItemType.TOGGLE) {
            controller.requestToggle(item);
        } else if (item.type() == ItemType.ACTION) {
            if (host != null) host.onCardAction(this, item);
        }
        return true;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (item == null) return;
        int width = getWidth();
        int height = getHeight();
        float radius = dp(20f);
        cardRect.set(0f, 0f, width, height);
        boolean active = isActive();
        boolean error = isStatusError();

        int save = canvas.save();
        if (!available) {
            save = canvas.saveLayerAlpha(0f, 0f, width, height, 163, Canvas.ALL_SAVE_FLAG);
        }
        float scale = pressed ? 0.985f : 1f;
        canvas.scale(scale, scale, width / 2f, height / 2f);

        if (active || busy || error) {
            int glowColor = error ? StarTokens.DANGER : accent.accent;
            StarPaint.drawGlow(canvas, cardRect, radius, glowColor, error ? 0.7f : 1f, glowPaint);
        }

        if (active) {
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, width, height,
                    new int[] { accent.soft, StarTokens.alpha(0xFFFFFFFF, 0.05f), StarTokens.alpha(0xFFFFFFFF, 0.035f) },
                    new float[] { 0f, 0.58f, 1f }, Shader.TileMode.CLAMP));
        } else {
            paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, width, height,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.092f), StarTokens.alpha(0xFFFFFFFF, 0.037f) },
                    null, Shader.TileMode.CLAMP));
        }
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setShader(null);

        if (error) {
            borderPaint.setColor(StarTokens.alpha(StarTokens.DANGER, 0.34f));
        } else if (active || busy) {
            borderPaint.setColor(accent.glow);
        } else {
            borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.095f));
        }
        canvas.drawRoundRect(cardRect, radius, radius, borderPaint);

        // top inner highlight
        paint.setAlpha(255); paint.setShader(new LinearGradient(0f, 0f, 0f, dp(24f),
                new int[] { StarTokens.alpha(0xFFFFFFFF, active ? 0.18f : 0.11f), 0x00FFFFFF },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setShader(null);

        // icon tile
        float iconSize = dp(41f);
        float iconLeft = dp(12f);
        float headerHeight;
        float descHeight = descLayout == null ? 0f : descLayout.getHeight();
        float textHeight = dp(18f) + (descHeight > 0 ? dp(3f) + descHeight : 0f) + statusHeight();
        if (isRowLayout()) {
            iconTile.set(iconLeft, (height - iconSize) / 2f, iconLeft + iconSize, (height - iconSize) / 2f + iconSize);
        } else {
            headerHeight = Math.max(dp(41f), textHeight);
            iconTile.set(iconLeft, dp(13f), iconLeft + iconSize, dp(13f) + iconSize);
        }
        float iconRadius = dp(15f);
        if (active) {
            paint.setAlpha(255); paint.setShader(new LinearGradient(iconTile.left, iconTile.top, iconTile.right, iconTile.bottom,
                    new int[] { accent.bright, accent.accent }, null, Shader.TileMode.CLAMP));
        } else {
            paint.setAlpha(255); paint.setShader(new LinearGradient(iconTile.left, iconTile.top, iconTile.right, iconTile.bottom,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.14f), StarTokens.alpha(0xFFFFFFFF, 0.04f) },
                    null, Shader.TileMode.CLAMP));
        }
        canvas.drawRoundRect(iconTile, iconRadius, iconRadius, paint);
        paint.setShader(null);
        borderPaint.setColor(active ? accent.glow : StarTokens.alpha(0xFFFFFFFF, 0.12f));
        canvas.drawRoundRect(iconTile, iconRadius, iconRadius, borderPaint);
        iconRect.set(iconTile.left + dp(10f), iconTile.top + dp(10f), iconTile.right - dp(10f), iconTile.bottom - dp(10f));
        StarIcons.draw(canvas, item.iconKey(), iconRect, active ? 0xFFFFFFFF : accent.bright, iconStroke, iconFill);

        // text block
        float tx = textLeft();
        float textTop = isRowLayout() ? (height - textHeight) / 2f : dp(13f);
        float titleBaseline = textTop - titlePaint.ascent();
        String title = item.label();
        String tag = tagText();
        float maxTitleWidth = width - tx - dp(12f);
        if (tag != null) {
            float tagWidth = tagPaint.measureText(tag) + dp(10f);
            maxTitleWidth -= tagWidth + dp(6f);
        }
        if (item.type() == ItemType.SLIDER) {
            maxTitleWidth -= dp(62f) + dp(8f);
        }
        if (isRowLayout() && control != null) {
            maxTitleWidth -= control.getMeasuredWidth() + dp(10f);
        }
        CharSequence titleText = TextUtils.ellipsize(title, titlePaint, Math.max(dp(20f), maxTitleWidth),
                TextUtils.TruncateAt.END);
        titlePaint.setColor(0xFFFBF9FF);
        canvas.drawText(titleText, 0, titleText.length(), tx, titleBaseline, titlePaint);
        float titleWidth = titlePaint.measureText(titleText, 0, titleText.length());
        if (tag != null) {
            float tagLeft = tx + titleWidth + dp(6f);
            float tagTop = textTop + dp(1f);
            float tagWidth = tagPaint.measureText(tag) + dp(10f);
            RectF tagRect = new RectF(tagLeft, tagTop, tagLeft + tagWidth, tagTop + dp(15f));
            float tagRadius = dp(6f);
            paint.setShader(null);
            if (tagMuted()) {
                paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.05f));
                borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.11f));
                tagPaint.setColor(StarTokens.INK_3);
            } else {
                paint.setColor(StarTokens.alpha(accent.accent, 0.14f));
                borderPaint.setColor(StarTokens.alpha(accent.bright, 0.2f));
                tagPaint.setColor(accent.bright);
            }
            canvas.drawRoundRect(tagRect, tagRadius, tagRadius, paint);
            canvas.drawRoundRect(tagRect, tagRadius, tagRadius, borderPaint);
            float tagBaseline = tagRect.centerY() - (tagPaint.descent() + tagPaint.ascent()) / 2f;
            canvas.drawText(tag, tagRect.left + dp(5f), tagBaseline, tagPaint);
        }

        float descTop = textTop + dp(18f) + (descHeight > 0 ? dp(3f) : 0f);
        if (descLayout != null) {
            canvas.save();
            canvas.translate(tx, descTop);
            descLayout.draw(canvas);
            canvas.restore();
        }
        String status = statusText();
        if (status != null) {
            float statusTop = descTop + descHeight + dp(3f);
            int color = isStatusError() ? StarTokens.DANGER_STRONG
                    : (isStatusUnavailable() ? StarTokens.INK_3 : accent.bright);
            statusPaint.setColor(color);
            float dotRadius = dp(2f);
            float dotAlpha = busy ? 0.45f + 0.55f * pulse : 0.9f;
            paint.setShader(null);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(StarTokens.alpha(color, dotAlpha));
            float dotCx = tx + dotRadius;
            float dotCy = statusTop + dp(7.5f);
            canvas.drawCircle(dotCx, dotCy, dotRadius, paint);
            if (busy) {
                paint.setColor(StarTokens.alpha(color, 0.25f * (1f - pulse)));
                canvas.drawCircle(dotCx, dotCy, dotRadius + dp(2f) * pulse, paint);
            }
            float maxStatusWidth = width - tx - dp(12f) - dp(8f);
            if (isRowLayout() && control != null) {
                maxStatusWidth -= control.getMeasuredWidth() + dp(10f);
            }
            CharSequence statusText = TextUtils.ellipsize(status, statusPaint, Math.max(dp(20f), maxStatusWidth),
                    TextUtils.TruncateAt.END);
            float statusBaseline = statusTop - statusPaint.ascent();
            canvas.drawText(statusText, 0, statusText.length(), tx + dp(7f), statusBaseline, statusPaint);
        }

        // slider value pill
        if (item.type() == ItemType.SLIDER) {
            String valueText = MenuStateMachine.formatSlider(item, sliderDisplay);
            float pillW = Math.max(dp(58f), pillPaint.measureText(valueText) + dp(18f));
            float pillH = dp(30f);
            float pillRight = width - dp(12f);
            float pillTop = (isRowLayout() ? (height - pillH) / 2f : dp(13f));
            pillRect.set(pillRight - pillW, pillTop, pillRight, pillTop + pillH);
            float pillRadius = dp(12f);
            paint.setAlpha(255); paint.setShader(new LinearGradient(pillRect.left, pillRect.top, pillRect.right, pillRect.bottom,
                    new int[] { accent.soft, StarTokens.alpha(0xFFFFFFFF, 0.1f) },
                    null, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(pillRect, pillRadius, pillRadius, paint);
            paint.setShader(null);
            borderPaint.setColor(accent.glow);
            canvas.drawRoundRect(pillRect, pillRadius, pillRadius, borderPaint);
            pillPaint.setColor(accent.bright);
            float baseline = pillRect.centerY() - (pillPaint.descent() + pillPaint.ascent()) / 2f;
            float px = pillRect.centerX() - pillPaint.measureText(valueText) / 2f;
            canvas.drawText(valueText, px, baseline, pillPaint);
        }

        // press sweep
        if (sweep > 0f && sweep < 1f) {
            clipPath.reset();
            clipPath.addRoundRect(cardRect, radius, radius, Path.Direction.CW);
            canvas.save();
            canvas.clipPath(clipPath);
            float bandX = -width * 0.85f + sweep * width * 1.7f;
            float bandW = width * 0.42f;
            paint.setAlpha(255); paint.setShader(new LinearGradient(bandX, 0f, bandX + bandW, height * 0.6f,
                    new int[] { 0x00FFFFFF, StarTokens.alpha(0xFFFFFFFF, 0.10f), 0x00FFFFFF },
                    new float[] { 0f, 0.5f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawRect(0f, 0f, width, height, paint);
            paint.setShader(null);
            canvas.restore();
        }

        canvas.restoreToCount(save);
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        stopPulse();
        if (sweepAnim != null) { sweepAnim.cancel(); sweepAnim = null; }
    }

    private static final class StarTokensText {
        static TextPaint of(int color, float size, android.graphics.Typeface typeface) {
            TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
            p.setColor(color);
            p.setTextSize(size);
            p.setTypeface(typeface);
            return p;
        }
    }
}
