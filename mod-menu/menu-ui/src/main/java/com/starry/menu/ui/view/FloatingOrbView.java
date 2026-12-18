package com.starry.menu.ui.view;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityNodeInfo;

import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.StarIcons;
import com.starry.menu.ui.theme.StarTokens;

/** Floating orb using the same artwork as the starry native menu FAB. */
public final class FloatingOrbView extends View {
    public interface Listener {
        void onOrbClick();
        /** 拖动开始：此后 onOrbDragTo 给的是相对父容器左上角的目标位置。 */
        default void onOrbDragStart() { }
        default void onOrbDragTo(float left, float top) { }
        default void onOrbDragEnd() { }
    }

    private final float density;
    private final int touchSlop;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Paint fallbackPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF iconRect = new RectF();
    private final RectF dstRect = new RectF();
    private final Bitmap bitmap;
    private Listener listener;
    private boolean motionEnabled = true;
    private boolean pressed;
    private boolean dragging;
    private float pressScale = 1f;
    private float downRawX, downRawY, startLeft, startTop;

    public FloatingOrbView(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        touchSlop = Math.max(1, ViewConfiguration.get(context).getScaledTouchSlop());
        Bitmap decoded = null;
        try { decoded = BitmapFactory.decodeResource(context.getResources(), R.drawable.orb_icon); } catch (Throwable ignored) { }
        bitmap = decoded;
        setClickable(true);
        setFocusable(true);
        setContentDescription(context.getString(R.string.menu_open));
    }

    private float dp(float v) { return v * density; }

    public void setListener(Listener value) { this.listener = value; }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
        if (!value) { pressed = false; pressScale = 1f; }
        invalidate();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int size = (int) dp(72f);
        setMeasuredDimension(resolveSize(size, widthMeasureSpec), resolveSize(size, heightMeasureSpec));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float cx = getWidth() / 2f;
        float cy = getHeight() / 2f;
        float size = Math.min(getWidth(), getHeight());
        canvas.save();
        canvas.translate(cx, cy);
        canvas.scale(pressScale, pressScale);
        if (bitmap != null && !bitmap.isRecycled()) {
            dstRect.set(-size / 2f, -size / 2f, size / 2f, size / 2f);
            canvas.drawBitmap(bitmap, null, dstRect, paint);
        } else {
            float radius = size * 0.42f;
            paint.setAlpha(255);
            paint.setShader(new RadialGradient(-radius * 0.32f, -radius * 0.38f, radius * 1.5f,
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.52f), StarTokens.alpha(0xFFC4B5FD, 0.30f),
                            StarTokens.alpha(StarTokens.BRAND, 0.34f), StarTokens.alpha(0xFF402C91, 0.62f),
                            StarTokens.alpha(0xFF100E30, 0.88f) },
                    new float[] { 0f, 0.22f, 0.46f, 0.72f, 1f }, Shader.TileMode.CLAMP));
            canvas.drawCircle(0f, 0f, radius, paint);
            paint.setShader(null);
            float iconSize = radius * 1.15f;
            iconRect.set(-iconSize / 2f, -iconSize / 2f, iconSize / 2f, iconSize / 2f);
            StarIcons.draw(canvas, "star", iconRect, 0xFFFFFFFF, iconStroke, iconFill);
        }
        canvas.restore();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = true;
                dragging = false;
                downRawX = event.getRawX();
                downRawY = event.getRawY();
                startLeft = getLeft();
                startTop = getTop();
                pressScale = motionEnabled ? 0.94f : 1f;
                invalidate();
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
                return true;
            case MotionEvent.ACTION_MOVE:
                float dx = event.getRawX() - downRawX;
                float dy = event.getRawY() - downRawY;
                if (!dragging && (dx * dx + dy * dy) > (float) touchSlop * touchSlop) {
                    dragging = true;
                    pressed = false;
                    pressScale = 1f;
                    if (listener != null) listener.onOrbDragStart();
                }
                if (dragging) {
                    if (listener != null) listener.onOrbDragTo(startLeft + dx, startTop + dy);
                    invalidate();
                    return true;
                }
                boolean inside = isInsideOrb(event.getX(), event.getY());
                if (pressed != inside) {
                    pressed = inside;
                    pressScale = inside && motionEnabled ? 0.94f : 1f;
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
                if (dragging) {
                    dragging = false;
                    pressed = false;
                    pressScale = 1f;
                    invalidate();
                    if (listener != null) listener.onOrbDragEnd();
                    return true;
                }
                boolean click = pressed && isInsideOrb(event.getX(), event.getY());
                pressed = false;
                pressScale = 1f;
                invalidate();
                if (click) performClick();
                return true;
            case MotionEvent.ACTION_CANCEL:
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
                if (dragging) {
                    dragging = false;
                    if (listener != null) listener.onOrbDragEnd();
                }
                pressed = false;
                pressScale = 1f;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private boolean isInsideOrb(float x, float y) {
        float cx = getWidth() / 2f;
        float cy = getHeight() / 2f;
        float dx = x - cx;
        float dy = y - cy;
        float r = Math.min(getWidth(), getHeight()) / 2f;
        return dx * dx + dy * dy <= r * r;
    }

    @Override
    public boolean performClick() {
        super.performClick();
        if (listener != null) listener.onOrbClick();
        return true;
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.Button");
        info.setContentDescription(getContext().getString(R.string.menu_open));
    }
}
