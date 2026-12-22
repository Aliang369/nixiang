package com.starry.menu.host;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;

/** 创意工坊快捷悬浮球：小圆形，点击开关，拖动换位置。 */
public final class Ppkdc2ShortcutBallView extends View {
    public interface Listener {
        void onBallClick(int index);
        void onBallDragStart(int index);
        void onBallDragTo(int index, float left, float top);
        void onBallDragEnd(int index);
    }
    private final int index;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float size;
    private final int slop;
    private Listener listener;
    private boolean active;
    private float downRawX, downRawY, startX, startY;
    private boolean dragging;

    public Ppkdc2ShortcutBallView(Context context, int index) {
        super(context);
        this.index = index;
        float d = context.getResources().getDisplayMetrics().density;
        this.size = 56f * d;
        this.slop = ViewConfiguration.get(context).getScaledTouchSlop();
        setClickable(true);
        setFocusable(false);
        setElevation(8f * d);
        text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(Typeface.DEFAULT_BOLD);
        text.setTextSize(11f * d);
        text.setColor(Color.WHITE);
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(1.2f * d);
    }

    public void setListener(Listener l) { this.listener = l; }

    public void setActiveState(boolean on) {
        if (active == on) return;
        active = on;
        invalidate();
    }

    @Override protected void onMeasure(int w, int h) {
        int s = Math.round(size);
        setMeasuredDimension(s, s);
    }

    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        float cx = getWidth() / 2f, cy = getHeight() / 2f;
        float r = Math.min(getWidth(), getHeight()) / 2f - 2f;
        if (active) {
            fill.setColor(0xF21DB6A6);
            c.drawCircle(cx, cy, r + 1f, fill);
            stroke.setColor(0xFFFFE08A);
            c.drawCircle(cx, cy, r - 1f, stroke);
            fill.setColor(0x66FFFFFF);
            c.drawCircle(cx, cy - r * 0.22f, r * 0.42f, fill);
        } else {
            fill.setColor(0xE6232550);
            c.drawCircle(cx, cy, r, fill);
            stroke.setColor(0x99FFFFFF);
            c.drawCircle(cx, cy, r - 1f, stroke);
        }
        Paint.FontMetrics fm = text.getFontMetrics();
        float baseline = cy - (fm.ascent + fm.descent) / 2f;
        c.drawText("快捷" + index, cx, baseline, text);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downRawX = e.getRawX(); downRawY = e.getRawY();
                startX = getX(); startY = getY();
                dragging = false;
                return true;
            case MotionEvent.ACTION_MOVE:
                float dx = e.getRawX() - downRawX, dy = e.getRawY() - downRawY;
                if (!dragging && Math.hypot(dx, dy) > slop) {
                    dragging = true;
                    if (listener != null) listener.onBallDragStart(index);
                }
                if (dragging && listener != null) listener.onBallDragTo(index, startX + dx, startY + dy);
                return true;
            case MotionEvent.ACTION_UP:
                if (dragging) {
                    dragging = false;
                    if (listener != null) listener.onBallDragEnd(index);
                } else {
                    performClick();
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
                if (dragging) {
                    dragging = false;
                    if (listener != null) listener.onBallDragEnd(index);
                }
                return true;
        }
        return super.onTouchEvent(e);
    }

    @Override public boolean performClick() {
        super.performClick();
        if (listener != null) listener.onBallClick(index);
        return true;
    }
}