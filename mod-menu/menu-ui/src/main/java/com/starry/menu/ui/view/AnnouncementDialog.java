package com.starry.menu.ui.view;

import android.animation.Animator;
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
import android.view.animation.LinearInterpolator;

import com.starry.menu.model.ActionTone;
import com.starry.menu.model.Announcement;
import com.starry.menu.ui.R;
import com.starry.menu.ui.draw.TextLayouts;
import com.starry.menu.ui.theme.StarTokens;

import java.util.ArrayList;
import java.util.List;

/**
 * 远程公告（新）蒙版弹窗：展示在 mod 主界面之上。
 * countdownSeconds=0：显示固定按钮「我知道了」点击关闭；
 * countdownSeconds>0：不显示按钮，按秒倒计时，归零自动关闭并进入下一条。
 * 多条公告按服务端排序依次展示，全部关闭后才移除蒙版。
 */
public final class AnnouncementDialog extends ViewGroup {
    public interface Listener {
        /** 单条公告关闭（按钮或倒计时归零）：用于记录 once_device 已读。 */
        void onAnnouncementDismissed(Announcement announcement);
        /** 队列全部展示完成、蒙版已收起。 */
        void onAllDismissed();
    }

    private final Context context;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint;
    private final TextPaint bodyPaint;
    private final TextPaint countdownPaint;
    private final RectF cardRect = new RectF();
    private final RectF contentRect = new RectF();
    private final RectF footerRect = new RectF();
    private final RectF scrollBarRect = new RectF();
    private final GlassButton ackButton;
    private final List<Announcement> queue = new ArrayList<Announcement>();
    private Listener listener;
    private Announcement current;
    private int index;
    private StaticLayout titleLayout;
    private StaticLayout bodyLayout;
    private boolean showing;
    private boolean motionEnabled = true;
    private int countdownTotal;
    private int countdownRemaining;
    private String countdownText = "";
    private ValueAnimator showAnim;
    private ValueAnimator countdownAnim;
    private float maxScrollY;
    private float scrollY;
    private float lastTouchY;
    private boolean dragging;
    private float innerPad;
    private float topPad;
    private float titleHeight;
    private float contentHeight;

    public AnnouncementDialog(Context context) {
        super(context);
        this.context = context;
        this.density = StarTokens.DESIGN_DENSITY;
        setWillNotDraw(false);
        setVisibility(GONE);
        setClickable(true);
        setFocusable(true);
        titlePaint = textPaint(0xFFFFFFFF, StarTokens.sp(context, 17f), StarTokens.BOLD);
        bodyPaint = textPaint(StarTokens.alpha(0xFFE8E8F5, 0.92f), StarTokens.sp(context, 14f), StarTokens.SANS);
        countdownPaint = textPaint(StarTokens.BRAND_PALE, StarTokens.sp(context, 13.5f), StarTokens.MEDIUM);
        borderPaint.setStyle(Paint.Style.STROKE);
        ackButton = new GlassButton(context);
        ackButton.setTone(ActionTone.PRIMARY);
        ackButton.setLabel(context.getString(R.string.announcement_ack));
        ackButton.setListener(new GlassButton.Listener() {
            @Override
            public void onClick(GlassButton button) {
                if (showing && current != null && countdownTotal == 0) finishCurrent();
            }
        });
        ackButton.setVisibility(GONE);
        addView(ackButton);
    }

    private TextPaint textPaint(int color, float size, android.graphics.Typeface typeface) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setColor(color);
        p.setTextSize(size);
        p.setTypeface(typeface);
        return p;
    }

    private float dp(float v) { return v * density; }

    public void setMotionEnabled(boolean value) {
        motionEnabled = value;
    }

    public boolean isShowing() { return showing; }

    /** 展示一组公告（已按服务端 sort_order 排好）。空列表直接回调 onAllDismissed。 */
    public void show(List<Announcement> items, Listener callback) {
        cancelShowAnim();
        stopCountdown();
        queue.clear();
        if (items != null) {
            for (int i = 0; i < items.size(); i++) {
                Announcement a = items.get(i);
                if (a != null) queue.add(a);
            }
        }
        listener = callback;
        index = 0;
        current = null;
        showing = false;
        if (queue.isEmpty()) {
            resetTransforms();
            setVisibility(GONE);
            if (listener != null) {
                Listener cb = listener;
                listener = null;
                cb.onAllDismissed();
            }
            return;
        }
        showing = true;
        setVisibility(VISIBLE);
        loadCurrent();
        if (!motionEnabled) {
            resetTransforms();
        } else {
            setAlpha(0f);
            setScaleX(0.96f);
            setScaleY(0.96f);
            showAnim = ValueAnimator.ofFloat(0f, 1f);
            showAnim.setDuration(220L);
            showAnim.setInterpolator(new DecelerateInterpolator(1.6f));
            showAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator animation) {
                    if (animation != showAnim) return;
                    float t = (Float) animation.getAnimatedValue();
                    setAlpha(t);
                    float s = 0.96f + 0.04f * t;
                    setScaleX(s);
                    setScaleY(s);
                }
            });
            showAnim.addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    if (animation == showAnim) showAnim = null;
                }
            });
            showAnim.start();
        }
    }

    /** 菜单被关闭/宿主销毁时静默收起（不触发已读、不触发队列继续）。 */
    public void dismissSilently() {
        cancelShowAnim();
        stopCountdown();
        showing = false;
        current = null;
        listener = null;
        queue.clear();
        dragging = false;
        resetTransforms();
        setVisibility(GONE);
    }

    /** 返回键被蒙版吞掉：公告只能通过按钮或倒计时关闭。 */
    public boolean handleBack() {
        return showing;
    }

    private void resetTransforms() {
        setAlpha(1f);
        setScaleX(1f);
        setScaleY(1f);
    }

    private void loadCurrent() {
        stopCountdown();
        scrollY = 0f;
        maxScrollY = 0f;
        dragging = false;
        if (index < 0 || index >= queue.size()) {
            current = null;
            return;
        }
        current = queue.get(index);
        countdownTotal = Math.max(0, current.countdownSeconds());
        countdownRemaining = countdownTotal;
        countdownText = countdownTotal > 0
                ? context.getString(R.string.announcement_countdown, countdownRemaining) : "";
        if (countdownTotal > 0) {
            ackButton.setVisibility(GONE);
            ackButton.setInteractive(false);
        } else {
            ackButton.setVisibility(VISIBLE);
            ackButton.setInteractive(true);
        }
        titleLayout = null;
        bodyLayout = null;
        requestLayout();
        invalidate();
        if (countdownTotal > 0) startCountdown();
    }

    private void startCountdown() {
        stopCountdown();
        final ValueAnimator anim = ValueAnimator.ofInt(countdownTotal, 0);
        anim.setDuration(countdownTotal * 1000L);
        anim.setInterpolator(new LinearInterpolator());
        anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                if (!showing || animation != countdownAnim) return;
                int value = (Integer) animation.getAnimatedValue();
                if (value != countdownRemaining) {
                    countdownRemaining = value;
                    countdownText = context.getString(R.string.announcement_countdown, value);
                    invalidate();
                }
            }
        });
        anim.addListener(new AnimatorListenerAdapter() {
            @Override
            public void onAnimationEnd(Animator animation) {
                if (!showing || animation != countdownAnim) return;
                countdownAnim = null;
                finishCurrent();
            }
        });
        countdownAnim = anim;
        anim.start();
    }

    private void stopCountdown() {
        if (countdownAnim != null) {
            ValueAnimator anim = countdownAnim;
            countdownAnim = null;
            anim.cancel();
        }
    }

    private void cancelShowAnim() {
        if (showAnim != null) {
            ValueAnimator anim = showAnim;
            showAnim = null;
            anim.cancel();
        }
    }

    private void finishCurrent() {
        if (!showing || current == null) return;
        stopCountdown();
        Announcement done = current;
        if (listener != null) listener.onAnnouncementDismissed(done);
        index++;
        if (index < queue.size()) {
            loadCurrent();
        } else {
            dismissAll();
        }
    }

    private void dismissAll() {
        showing = false;
        stopCountdown();
        dragging = false;
        cancelShowAnim();
        final Listener cb = listener;
        listener = null;
        if (!motionEnabled) {
            current = null;
            resetTransforms();
            setVisibility(GONE);
            if (cb != null) cb.onAllDismissed();
            return;
        }
        showAnim = ValueAnimator.ofFloat(1f, 0f);
        showAnim.setDuration(180L);
        showAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                if (animation != showAnim) return;
                float t = (Float) animation.getAnimatedValue();
                setAlpha(t);
                float s = 0.96f + 0.04f * t;
                setScaleX(s);
                setScaleY(s);
            }
        });
        showAnim.addListener(new AnimatorListenerAdapter() {
            private boolean canceled;

            @Override
            public void onAnimationCancel(Animator animation) {
                canceled = true;
            }

            @Override
            public void onAnimationEnd(Animator animation) {
                if (canceled) return;
                if (animation == showAnim) showAnim = null;
                current = null;
                resetTransforms();
                setVisibility(GONE);
                if (cb != null) cb.onAllDismissed();
            }
        });
        showAnim.start();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        cancelShowAnim();
        stopCountdown();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int height = MeasureSpec.getSize(heightMeasureSpec);
        if (current == null) {
            cardRect.setEmpty();
            contentRect.setEmpty();
            footerRect.setEmpty();
            ackButton.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.EXACTLY));
            setMeasuredDimension(width, height);
            return;
        }
        innerPad = dp(24f);
        topPad = dp(26f);
        float bottomPad = dp(24f);
        float titleGap = dp(12f);
        float footerGap = dp(18f);
        float footerH = dp(42f);
        int cardW = Math.min((int) dp(430f), Math.max(0, width - (int) dp(48f)));
        int innerW = Math.max(1, cardW - (int) (innerPad * 2f));
        titleLayout = buildCenteredTitle(current.title(), titlePaint, innerW);
        bodyLayout = TextLayouts.build(current.content(), bodyPaint, innerW, 0, 1.35f);
        titleHeight = titleLayout == null ? 0f : titleLayout.getHeight();
        float fullBodyH = bodyLayout == null ? 0f : bodyLayout.getHeight();
        float fixedH = topPad + titleHeight + titleGap + footerGap + footerH + bottomPad;
        float maxCardH = Math.max(dp(180f), height - dp(56f) * 2f);
        float cardH = Math.min(fixedH + fullBodyH, maxCardH);
        contentHeight = Math.max(dp(36f), cardH - fixedH);
        maxScrollY = Math.max(0f, fullBodyH - contentHeight);
        if (scrollY > maxScrollY) scrollY = maxScrollY;
        float left = (width - cardW) / 2f;
        float top = (height - cardH) / 2f;
        cardRect.set(left, top, left + cardW, top + cardH);
        float contentTop = top + topPad + titleHeight + titleGap;
        contentRect.set(left + innerPad, contentTop, left + cardW - innerPad, contentTop + contentHeight);
        footerRect.set(left + innerPad, contentTop + contentHeight + footerGap,
                left + cardW - innerPad, contentTop + contentHeight + footerGap + footerH);
        int btnWSpec = MeasureSpec.makeMeasureSpec((int) dp(190f), MeasureSpec.AT_MOST);
        int btnHSpec = MeasureSpec.makeMeasureSpec((int) dp(40f), MeasureSpec.EXACTLY);
        ackButton.measure(btnWSpec, btnHSpec);
        setMeasuredDimension(width, height);
    }

    /** 公告标题水平居中（最多 2 行，超出省略）。 */
    private StaticLayout buildCenteredTitle(String text, TextPaint paint, int width) {
        CharSequence safe = text == null ? "" : text;
        int w = Math.max(1, width);
        if (Build.VERSION.SDK_INT >= 23) {
            return StaticLayout.Builder.obtain(safe, 0, safe.length(), paint, w)
                    .setAlignment(Layout.Alignment.ALIGN_CENTER)
                    .setLineSpacing(0f, 1.15f)
                    .setIncludePad(false)
                    .setMaxLines(2)
                    .setEllipsize(TextUtils.TruncateAt.END)
                    .build();
        }
        return new StaticLayout(safe, paint, w, Layout.Alignment.ALIGN_CENTER, 1.15f, 0f, false);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (showing && current != null && countdownTotal == 0 && ackButton.getVisibility() == VISIBLE) {
            int bw = ackButton.getMeasuredWidth();
            int bh = ackButton.getMeasuredHeight();
            int cx = Math.round(cardRect.centerX());
            int cy = Math.round(footerRect.centerY());
            ackButton.layout(cx - bw / 2, cy - bh / 2, cx + bw / 2, cy + bh / 2);
        } else {
            ackButton.layout(0, 0, 0, 0);
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (current == null) return;
        // 不再绘制整屏黑色蒙版：公告卡片直接浮在主界面之上；全屏视图仍拦截触摸，避免误点主界面。
        // 玻璃公告卡片
        float radius = dp(24f);
        paint.setColor(StarTokens.alpha(0xFF1A1740, 0.96f));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setAlpha(255);
        paint.setShader(new LinearGradient(cardRect.left, cardRect.top, cardRect.right, cardRect.bottom,
                new int[] { StarTokens.alpha(0xFF4B3E96, 0.72f), StarTokens.alpha(0xFF14122F, 0.62f) },
                null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(cardRect, radius, radius, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        borderPaint.setStrokeWidth(dp(1.5f));
        borderPaint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.22f));
        canvas.drawRoundRect(cardRect, radius, radius, borderPaint);

        if (titleLayout != null) {
            canvas.save();
            canvas.translate(cardRect.left + innerPad, cardRect.top + topPad);
            titleLayout.draw(canvas);
            canvas.restore();
        }
        if (bodyLayout != null) {
            canvas.save();
            canvas.clipRect(contentRect);
            canvas.translate(contentRect.left, contentRect.top - scrollY);
            bodyLayout.draw(canvas);
            canvas.restore();
        }
        if (maxScrollY > 0f) {
            float trackW = dp(2.5f);
            float right = contentRect.right + dp(4f);
            scrollBarRect.set(right, contentRect.top, right + trackW, contentRect.bottom);
            paint.setColor(StarTokens.alpha(0xFFFFFFFF, 0.10f));
            canvas.drawRoundRect(scrollBarRect, trackW / 2f, trackW / 2f, paint);
            float ratio = contentHeight / (contentHeight + maxScrollY);
            float thumbH = Math.max(dp(18f), contentRect.height() * ratio);
            float travel = contentRect.height() - thumbH;
            float thumbTop = contentRect.top + (maxScrollY > 0f ? travel * (scrollY / maxScrollY) : 0f);
            scrollBarRect.set(right, thumbTop, right + trackW, thumbTop + thumbH);
            paint.setColor(StarTokens.alpha(StarTokens.BRAND_PALE, 0.55f));
            canvas.drawRoundRect(scrollBarRect, trackW / 2f, trackW / 2f, paint);
            paint.setAlpha(255);
        }
        if (countdownTotal > 0) {
            String text = countdownText;
            float tw = countdownPaint.measureText(text);
            float baseline = footerRect.centerY() - (countdownPaint.descent() + countdownPaint.ascent()) / 2f;
            canvas.drawText(text, cardRect.centerX() - tw / 2f, baseline, countdownPaint);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!showing) return current != null && getVisibility() == VISIBLE;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                lastTouchY = event.getY();
                dragging = maxScrollY > 0f && contentRect.contains(event.getX(), event.getY());
                return true;
            case MotionEvent.ACTION_MOVE:
                if (dragging) {
                    float dy = lastTouchY - event.getY();
                    lastTouchY = event.getY();
                    float next = scrollY + dy;
                    if (next < 0f) next = 0f;
                    if (next > maxScrollY) next = maxScrollY;
                    if (next != scrollY) {
                        scrollY = next;
                        invalidate();
                    }
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
            case MotionEvent.ACTION_UP:
                dragging = false;
                return true;
            default:
                return true;
        }
    }
}
