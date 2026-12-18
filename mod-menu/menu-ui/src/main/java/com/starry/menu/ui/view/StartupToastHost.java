package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.TextView;

import com.starry.menu.ui.theme.StarTokens;

/** 开屏 Toast：程序启动即显示，纯文字（无图标）。 */
public final class StartupToastHost extends ViewGroup {
    private final Context context;
    private final float density;
    private TextView current;
    private int safeBottom;
    private final Runnable dismissTask = new Runnable() {
        @Override
        public void run() {
            dismiss();
        }
    };

    public StartupToastHost(Context context) {
        super(context);
        this.context = context;
        this.density = context.getResources().getDisplayMetrics().density;
        setWillNotDraw(true);
        setClickable(false);
        setFocusable(false);
    }

    private float dp(float v) { return v * density; }

    public void setSafeBottom(int px) {
        if (safeBottom == px) return;
        safeBottom = px;
        requestLayout();
    }

    public void show(String message) {
        removeCallbacks(dismissTask);
        if (current != null) {
            removeView(current);
            current = null;
        }
        String text = message == null ? "" : message.trim();
        if (text.isEmpty()) return;
        TextView tv = new TextView(context);
        tv.setText(text);
        tv.setTextColor(StarTokens.INK_SOFT);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f);
        tv.setGravity(Gravity.CENTER);
        tv.setMaxLines(2);
        tv.setEllipsize(TextUtils.TruncateAt.END);
        tv.setLineSpacing(0f, 1.15f);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xE018163B);
        bg.setCornerRadius(dp(15f));
        bg.setStroke(Math.max(1, Math.round(dp(1f))), 0x29FFFFFF);
        tv.setBackground(bg);
        tv.setPadding(Math.round(dp(18f)), Math.round(dp(10f)), Math.round(dp(18f)), Math.round(dp(10f)));
        current = tv;
        addView(tv);
        requestLayout();
        final TextView view = tv;
        tv.post(new Runnable() {
            @Override
            public void run() {
                if (current != view) return;
                view.setAlpha(0f);
                view.setTranslationY(dp(10f));
                view.animate().alpha(1f).translationY(0f).setDuration(220L).start();
            }
        });
        postDelayed(dismissTask, 2900L);
    }

    private void dismiss() {
        removeCallbacks(dismissTask);
        final TextView view = current;
        if (view == null) return;
        view.animate().alpha(0f).setDuration(180L).withEndAction(new Runnable() {
            @Override
            public void run() {
                if (current == view) {
                    removeView(view);
                    current = null;
                }
            }
        }).start();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int maxW = Math.min((int) dp(390f), Math.max(0, width - (int) dp(32f)));
        if (current != null) {
            current.measure(MeasureSpec.makeMeasureSpec(maxW, MeasureSpec.AT_MOST),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
        }
        setMeasuredDimension(width, MeasureSpec.getSize(heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (current == null) return;
        int width = getWidth();
        int height = getHeight();
        int cw = current.getMeasuredWidth();
        int ch = current.getMeasuredHeight();
        int left = (width - cw) / 2;
        int top = height - safeBottom - (int) dp(26f) - ch;
        if (top < 0) top = 0;
        current.layout(left, top, left + cw, top + ch);
    }

    @Override
    public boolean onTouchEvent(android.view.MotionEvent event) {
        return false;
    }
}
