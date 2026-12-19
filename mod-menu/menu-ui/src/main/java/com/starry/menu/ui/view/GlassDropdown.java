package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.text.TextPaint;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.LinearLayout;
import android.widget.PopupWindow;
import android.widget.ScrollView;
import android.widget.TextView;

import com.starry.menu.model.MenuOption;
import com.starry.menu.ui.theme.StarTokens;

import java.util.ArrayList;
import java.util.List;

/** 玻璃态下拉选择框：外观与输入框一致，点击弹出可滚动的选项列表；选择只改草稿，由绑定的「应用」按钮提交。 */
public final class GlassDropdown extends View {
    public interface Listener {
        void onSelected(GlassDropdown view, String value);
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint border = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint valuePaint;
    private final TextPaint placeholderPaint;
    private final RectF fieldRect = new RectF();
    private final RectF fieldBorder = new RectF();
    private final Path chevron = new Path();
    private final List<MenuOption> options = new ArrayList<MenuOption>();
    private int accent = StarTokens.BRAND;
    private int accentBright = StarTokens.BRAND_SOFT;
    private boolean motionEnabled = true;
    private boolean interactive = true;
    private boolean busy;
    private boolean pressed;
    private String selectedValue = "";
    private String placeholder = "";
    private Listener listener;
    private PopupWindow popup;

    public GlassDropdown(Context context) {
        super(context);
        this.context = context;
        density = StarTokens.DESIGN_DENSITY;
        valuePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        valuePaint.setTextSize(StarTokens.sp(context, 12.5f));
        valuePaint.setTypeface(StarTokens.SANS);
        placeholderPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        placeholderPaint.setTextSize(StarTokens.sp(context, 12.5f));
        placeholderPaint.setTypeface(StarTokens.SANS);
        placeholderPaint.setColor(StarTokens.alpha(StarTokens.INK_2, 0.55f));
        border.setStyle(Paint.Style.STROKE);
        setWillNotDraw(false);
        setClickable(true);
        setFocusable(true);
    }

    private float dp(float v) { return v * density; }

    public void setAccent(int accentColor, int brightColor) {
        this.accent = accentColor;
        this.accentBright = brightColor;
        invalidate();
    }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
    }

    public void setPlaceholder(String text) {
        placeholder = text == null ? "" : text;
        invalidate();
    }

    public void setListener(Listener value) {
        listener = value;
    }

    public void setOptions(List<MenuOption> list, String selected) {
        options.clear();
        if (list != null) options.addAll(list);
        selectedValue = selected == null ? "" : selected;
        invalidate();
    }

    public void setSelected(String value) {
        String next = value == null ? "" : value;
        boolean changed = !next.equals(selectedValue);
        selectedValue = next;
        if (changed) invalidate();
    }

    public String selectedValue() {
        return selectedValue;
    }

    public void setBusy(boolean value) {
        if (busy == value) return;
        busy = value;
        if (busy) dismissPopup();
        invalidate();
    }

    public void setInteractive(boolean value) {
        if (interactive == value) return;
        interactive = value;
        if (!interactive) dismissPopup();
        invalidate();
    }

    private MenuOption selectedOption() {
        for (int i = 0; i < options.size(); i++) {
            if (options.get(i).value().equals(selectedValue)) return options.get(i);
        }
        return options.isEmpty() ? null : options.get(0);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        if (MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.UNSPECIFIED || height <= 0) {
            height = (int) dp(44f);
        }
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int width = getWidth();
        int height = getHeight();
        float alpha = !interactive ? 0.42f : (busy ? 0.6f : 1f);
        int save = canvas.saveLayerAlpha(0f, 0f, width, height, Math.round(255f * alpha), Canvas.ALL_SAVE_FLAG);
        float radius = dp(12f);
        fieldRect.set(0f, 0f, width, height);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFFFFFFFF, pressed ? 0.11f : 0.06f));
        canvas.drawRoundRect(fieldRect, radius, radius, paint);
        paint.setShader(null);
        paint.setColor(StarTokens.alpha(0xFF0E0F23, 0.35f));
        canvas.drawRoundRect(new RectF(0f, 0f, width, height * 0.5f), radius, radius, paint);
        border.setStrokeWidth(dp(1f));
        border.setColor(StarTokens.alpha(accentBright, busy ? 0.62f : 0.34f));
        float inset = dp(0.5f);
        fieldBorder.set(inset, inset, width - inset, height - inset);
        canvas.drawRoundRect(fieldBorder, radius - inset, radius - inset, border);

        MenuOption option = selectedOption();
        String text = option == null ? "" : option.label();
        boolean empty = text.isEmpty();
        float chevronW = dp(22f);
        float maxText = Math.max(dp(20f), width - dp(14f) * 2f - chevronW);
        TextPaint tp = empty ? placeholderPaint : valuePaint;
        tp.setColor(empty ? placeholderPaint.getColor() : 0xFFF4F0FF);
        CharSequence shown = TextUtils.ellipsize(empty ? placeholder : text, tp, maxText, TextUtils.TruncateAt.END);
        float baseline = height / 2f - (tp.descent() + tp.ascent()) / 2f;
        canvas.drawText(shown, 0, shown.length(), dp(14f), baseline, tp);

        float cx = width - dp(14f) - dp(6f);
        float cy = height / 2f;
        chevron.reset();
        chevron.moveTo(cx - dp(5f), cy - dp(2.5f));
        chevron.lineTo(cx, cy + dp(2.5f));
        chevron.lineTo(cx + dp(5f), cy - dp(2.5f));
        border.setStrokeWidth(dp(1.8f));
        border.setStrokeCap(Paint.Cap.ROUND);
        border.setStrokeJoin(Paint.Join.ROUND);
        border.setColor(StarTokens.alpha(accentBright, 0.9f));
        canvas.drawPath(chevron, border);
        canvas.restoreToCount(save);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!interactive || busy) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = true;
                invalidate();
                return true;
            case MotionEvent.ACTION_UP:
                pressed = false;
                invalidate();
                if (event.getX() >= 0f && event.getX() <= getWidth()
                        && event.getY() >= 0f && event.getY() <= getHeight()) {
                    performClick();
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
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
        if (!interactive || busy) return false;
        if (popup != null && popup.isShowing()) {
            dismissPopup();
        } else {
            showPopup();
        }
        return true;
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        MenuOption option = selectedOption();
        info.setClassName("android.widget.Spinner");
        info.setContentDescription(option == null ? "" : option.label());
    }

    private void dismissPopup() {
        if (popup != null) {
            try { popup.dismiss(); } catch (Throwable ignored) { }
            popup = null;
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        dismissPopup();
        super.onDetachedFromWindow();
    }

    private void showPopup() {
        if (options.isEmpty() || !isAttachedToWindow()) return;
        dismissPopup();
        final ScrollView scroll = new ScrollView(context);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.setFillViewport(false);
        final LinearLayout list = new LinearLayout(context);
        list.setOrientation(LinearLayout.VERTICAL);
        int rowH = (int) dp(42f);
        int pad = (int) dp(6f);
        for (int i = 0; i < options.size(); i++) {
            final MenuOption opt = options.get(i);
            boolean sel = opt.value().equals(selectedValue);
            TextView row = new TextView(context);
            row.setText(opt.label());
            row.setSingleLine(true);
            row.setEllipsize(TextUtils.TruncateAt.END);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setTextSize(TypedValue.COMPLEX_UNIT_PX, StarTokens.sp(context, 12.5f));
            row.setTypeface(sel ? StarTokens.MEDIUM : StarTokens.SANS);
            row.setTextColor(sel ? 0xFFFFFFFF : StarTokens.INK_SOFT);
            GradientDrawable bg = new GradientDrawable();
            bg.setCornerRadius(dp(10f));
            bg.setColor(sel ? StarTokens.alpha(accent, 0.28f) : Color.TRANSPARENT);
            row.setBackground(bg);
            row.setPadding((int) dp(12f), 0, (int) dp(12f), 0);
            row.setLayoutParams(new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, rowH));
            row.setOnClickListener(new OnClickListener() {
                @Override
                public void onClick(View v) {
                    setSelected(opt.value());
                    dismissPopup();
                    if (listener != null) listener.onSelected(GlassDropdown.this, opt.value());
                }
            });
            list.addView(row);
        }
        scroll.addView(list, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        GradientDrawable panel = new GradientDrawable();
        panel.setCornerRadius(dp(14f));
        panel.setColor(0xFF1B1D44);
        panel.setStroke(Math.max(1, (int) dp(1f)), StarTokens.alpha(0xFFFFFFFF, 0.16f));
        scroll.setBackground(panel);
        scroll.setPadding(pad, pad, pad, pad);
        int contentH = options.size() * rowH + pad * 2;
        int height = Math.min(contentH, (int) dp(300f));
        int width = Math.max(getWidth(), (int) dp(140f));
        PopupWindow pw = new PopupWindow(scroll, width, height, true);
        pw.setOutsideTouchable(true);
        pw.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        pw.setInputMethodMode(PopupWindow.INPUT_METHOD_NOT_NEEDED);
        pw.setOnDismissListener(new PopupWindow.OnDismissListener() {
            @Override
            public void onDismiss() {
                if (popup == pw) popup = null;
            }
        });
        try {
            pw.showAsDropDown(this, 0, (int) dp(6f));
            popup = pw;
        } catch (Throwable ignored) {
            popup = null;
        }
    }
}
