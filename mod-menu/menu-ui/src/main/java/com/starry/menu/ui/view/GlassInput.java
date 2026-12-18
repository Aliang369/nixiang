package com.starry.menu.ui.view;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.text.TextWatcher;
import android.text.method.PasswordTransformationMethod;
import android.view.Gravity;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.animation.AccelerateDecelerateInterpolator;
import android.widget.EditText;

import com.starry.menu.ui.theme.StarTokens;

public final class GlassInput extends EditText {
    public interface Listener {
        void onTextChanged(GlassInput input, String text);
        void onFocusChanged(GlassInput input, boolean focused);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint border = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private final float density;
    private int accent = StarTokens.BRAND;
    private boolean interactive = true;
    private boolean motionEnabled = true;
    private boolean internalChange;
    private Listener listener;
    private float focusPulse = 0f;
    private ValueAnimator focusPulseAnim;

    public GlassInput(Context context) {
        super(context);
        density = com.starry.menu.ui.theme.StarTokens.DESIGN_DENSITY;
        setBackground(null);
        setSingleLine(true);
        setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, StarTokens.sp(context, 12.5f));
        setTextColor(0xFFFFFFFF);
        setHintTextColor(StarTokens.alpha(StarTokens.INK_3, 0.56f));
        setTypeface(StarTokens.SANS);
        setPadding((int) dp(12f), 0, (int) dp(12f), 0);
        setInputType(android.text.InputType.TYPE_CLASS_TEXT);
        setSingleLine(true);
        setImeOptions(EditorInfo.IME_ACTION_DONE);
        setSelectAllOnFocus(false);
        setFocusable(true);
        setFocusableInTouchMode(true);
        border.setStyle(Paint.Style.STROKE);
        addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) { }
            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) { }
            @Override
            public void afterTextChanged(Editable s) {
                if (!internalChange && listener != null) {
                    listener.onTextChanged(GlassInput.this, s == null ? "" : s.toString());
                }
            }
        });
        setOnFocusChangeListener(new OnFocusChangeListener() {
            @Override
            public void onFocusChange(android.view.View v, boolean hasFocus) {
                invalidate();
                updateFocusPulse();
                if (listener != null) listener.onFocusChanged(GlassInput.this, hasFocus);
            }
        });
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void setAccent(int value) {
        accent = value;
        invalidate();
    }

    public void setMotionEnabled(boolean value) {
        if (motionEnabled == value) return;
        motionEnabled = value;
        updateFocusPulse();
        invalidate();
    }

    public void setFieldTextSize(float spValue) {
        setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, StarTokens.sp(getContext(), spValue));
    }

    public void setPasswordInput(boolean mask) {
        int type = InputType.TYPE_CLASS_TEXT;
        if (mask) type |= InputType.TYPE_TEXT_VARIATION_PASSWORD;
        setInputType(type);
        setSingleLine(true);
        setTypeface(StarTokens.SANS);
        // setSingleLine(true) replaces the transformation with SingleLineTransformationMethod,
        // which would leave the password visible; install the mask explicitly last.
        setTransformationMethod(mask ? PasswordTransformationMethod.getInstance() : null);
    }

    public void setEmailInput() {
        setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS);
        setSingleLine(true);
    }

    public void setNumberInput() {
        setInputType(InputType.TYPE_CLASS_NUMBER);
        setSingleLine(true);
    }

    public void setMaxLength(int maxLength) {
        if (maxLength > 0) {
            setFilters(new InputFilter[] { new InputFilter.LengthFilter(maxLength) });
        }
    }

    public void setFieldValue(String value) {
        String safe = value == null ? "" : value;
        if (safe.equals(getText().toString())) return;
        internalChange = true;
        setText(safe);
        setSelection(safe.length());
        internalChange = false;
    }

    public void setInteractive(boolean value) {
        interactive = value;
        setEnabled(value);
        setFocusable(value);
        setFocusableInTouchMode(value);
        setAlpha(value ? 1f : 0.55f);
        updateFocusPulse();
        invalidate();
    }

    private void updateFocusPulse() {
        boolean should = motionEnabled && interactive && isAttachedToWindow() && isShown()
                && getWindowVisibility() == VISIBLE && isFocused();
        if (should) startFocusPulse(); else stopFocusPulse();
    }

    private void startFocusPulse() {
        if (focusPulseAnim != null) return;
        focusPulseAnim = ValueAnimator.ofFloat(0f, 1f);
        focusPulseAnim.setDuration(1800L);
        focusPulseAnim.setRepeatCount(ValueAnimator.INFINITE);
        focusPulseAnim.setRepeatMode(ValueAnimator.REVERSE);
        focusPulseAnim.setInterpolator(new AccelerateDecelerateInterpolator());
        focusPulseAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                focusPulse = (Float) animation.getAnimatedValue();
                invalidate();
            }
        });
        focusPulseAnim.start();
    }

    private void stopFocusPulse() {
        if (focusPulseAnim != null) {
            focusPulseAnim.cancel();
            focusPulseAnim = null;
        }
        focusPulse = 0f;
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        updateFocusPulse();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        stopFocusPulse();
    }

    @Override
    protected void onVisibilityChanged(View changedView, int visibility) {
        super.onVisibilityChanged(changedView, visibility);
        updateFocusPulse();
    }

    @Override
    public void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        updateFocusPulse();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = resolveSize((int) dp(180f), widthMeasureSpec);
        int height = resolveSize((int) dp(44f), heightMeasureSpec);
        // Let TextView build its text/hint layouts at the final field size; skipping super left
        // the hint layout measured with one character per line until the next relayout.
        super.onMeasure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY));
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        rect.set(dp(0.5f), dp(0.5f), getWidth() - dp(0.5f), getHeight() - dp(0.5f));
        float radius = dp(14f);
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(isFocused() ? StarTokens.alpha(0xFF0B0C28, 0.44f) : StarTokens.alpha(0xFF07091D, 0.28f));
        canvas.drawRoundRect(rect, radius, radius, paint);
        if (isFocused()) {
            float pulse = focusPulseAnim != null ? focusPulse : 0f;
            border.setStrokeWidth(dp(3f));
            border.setColor(StarTokens.alpha(accent, 0.13f + 0.12f * pulse));
            canvas.drawRoundRect(rect, radius, radius, border);
            border.setStrokeWidth(dp(1f));
            border.setColor(StarTokens.alpha(accent, 0.55f + 0.35f * pulse));
        } else {
            border.setStrokeWidth(dp(1f));
            border.setColor(StarTokens.alpha(0xFFFFFFFF, 0.13f));
        }
        canvas.drawRoundRect(rect, radius, radius, border);
        super.onDraw(canvas);
    }
}
