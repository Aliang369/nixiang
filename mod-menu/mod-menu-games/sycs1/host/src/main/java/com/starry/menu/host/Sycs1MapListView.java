package com.starry.menu.host;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.Locale;

import com.starry.menu.ui.theme.StarTokens;

/** 圣翼传说 创意工坊：地图传送平铺按钮列表（每个地图一张卡，点击直接传送）。 */
public final class Sycs1MapListView extends View {
    public interface Gate {
        boolean enabled();
        void teleport(int sceneIndex);
    }

    private static final int[] MAP_IDS = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85 };
    private static final String[] MAP_NAMES = { "森林之深1", "森林之深2", "森林之深3", "冰雪之地1", "冰雪之地2", "冰雪之地3", "沙漠遗迹1", "沙漠遗迹2", "沙漠遗迹3", "深渊墓穴1", "深渊墓穴2", "深渊墓穴3", "冰雪之地2隐藏地图", "沙漠遗迹2隐藏地图", "沙漠遗迹3隐藏地图", "森林之深1隐藏地图", "森林之深2隐藏地图", "森林之深3隐藏地图", "深渊墓穴1隐藏地图", "深渊墓穴2隐藏地图", "深渊墓穴3隐藏地图", "大秘境", "MainCity", "骷髅岛", "冰雪之地1隐藏地图", "冰雪之地3隐藏地图", "沙漠遗迹1隐藏地图", "骷髅岛隐藏地图", "格兰镇", "地下实验室", "实验室隐藏地图", "海底遗迹", "沙漠古迹", "原始秘境", "活动地图", "冰封之地", "地心矿洞", "废弃仓库", "尸王殿", "剑冢之地", "森林之深4", "地心矿洞2", "营地", "夜神殿", "西海岸", "星斗大森林", "南天门", "熔岩之地", "虚无空间", "埃及遗迹", "王者之路", "万魂殿", "超神器大陆", "吃鸡", "绝命后巷", "星斗蛛穴", "无尽魔塔", "深渊领域", "重返格兰镇", "地心世界", "修仙大陆", "门派大厅", "洞天福地", "天庭", "最终大道", "荒野求生", "魔王山", "虚天殿外围", "虚天殿内殿", "神界", "古或今困难面板", "天宫", "后院", "白骨洞", "罪恶之地", "蟠桃园", "齐天大圣团本面板", "转刀大佬", "封印之地", "罗布泊遗址", "空间站外廊", "空间站内舱", "晶星球" };

    private final Context context;
    private final float density;
    private final Gate gate;
    private final Paint bgPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint borderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint accentPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint titlePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final TextPaint hintPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final TextPaint idPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private int[] shownIds = MAP_IDS;
    private String[] shownNames = MAP_NAMES;
    private String query = "";
    private RectF[] rects = new RectF[MAP_IDS.length];
    private int columns = 2;
    private int pressed = -1;
    private boolean downInside;

    public Sycs1MapListView(Context context, Gate gate) {
        super(context);
        this.context = context;
        this.gate = gate;
        this.density = StarTokens.DESIGN_DENSITY;
        for (int i = 0; i < rects.length; i++) rects[i] = new RectF();
        borderPaint.setStyle(Paint.Style.STROKE);
        borderPaint.setStrokeWidth(dp(1f));
        accentPaint.setStyle(Paint.Style.STROKE);
        accentPaint.setStrokeWidth(dp(1f));
        titlePaint.setTextSize(StarTokens.sp(context, 12.5f));
        titlePaint.setTypeface(StarTokens.MEDIUM);
        hintPaint.setTextSize(StarTokens.sp(context, 10.5f));
        hintPaint.setTypeface(StarTokens.SANS);
        idPaint.setTextSize(StarTokens.sp(context, 9.5f));
        idPaint.setTypeface(StarTokens.SANS);
        setClickable(true);
    }

    /** 按关键词过滤地图卡片（名称子串，英文忽略大小写）。 */
    public void setQuery(String q) {
        String nq = q == null ? "" : q.trim().toLowerCase(Locale.ROOT);
        if (nq.equals(query)) return;
        query = nq;
        if (query.isEmpty()) {
            shownIds = MAP_IDS;
            shownNames = MAP_NAMES;
        } else {
            ArrayList<Integer> ids = new ArrayList<Integer>();
            ArrayList<String> names = new ArrayList<String>();
            for (int i = 0; i < MAP_NAMES.length; i++) {
                String nm = MAP_NAMES[i];
                if (nm != null && nm.toLowerCase(Locale.ROOT).contains(query)) {
                    ids.add(MAP_IDS[i]);
                    names.add(nm);
                }
            }
            shownIds = new int[ids.size()];
            shownNames = new String[names.size()];
            for (int i = 0; i < ids.size(); i++) {
                shownIds[i] = ids.get(i).intValue();
                shownNames[i] = names.get(i);
            }
        }
        rects = new RectF[shownIds.length];
        for (int i = 0; i < rects.length; i++) rects[i] = new RectF();
        pressed = -1;
        requestLayout();
        invalidate();
    }

    public int shownCount() { return shownIds.length; }

    private float dp(float v) { return v * density; }

    private boolean enabled() {
        return gate != null && gate.enabled();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (width <= 0) width = getResources().getDisplayMetrics().widthPixels;
        int padH = (int) dp(20f);
        int inner = Math.max(1, width - padH * 2);
        columns = inner >= (int) dp(300f) ? 3 : (inner >= (int) dp(200f) ? 2 : 1);
        int top = (int) dp(14f) + (int) dp(34f);
        int itemH = (int) dp(44f);
        int gap = (int) dp(10f);
        int rows = (shownIds.length + columns - 1) / columns;
        int height = top + rows * (itemH + gap) + (int) dp(14f);
        setMeasuredDimension(width, Math.max(height, (int) dp(160f)));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        int width = getWidth();
        int padH = (int) dp(20f);
        int inner = Math.max(1, width - padH * 2);
        int gap = (int) dp(10f);
        float itemW = (inner - gap * (columns - 1)) / (float) columns;
        int itemH = (int) dp(44f);
        int top = (int) dp(14f);
        boolean on = enabled();

        hintPaint.setColor(on ? StarTokens.INK_2 : StarTokens.DANGER_STRONG);
        String hint = on ? "点击地图卡片直接传送（使用游戏自带场景切换）"
                : "请先在「游戏功能」开启「地图传送」";
        CharSequence hintShown = TextUtils.ellipsize(hint, hintPaint, inner, TextUtils.TruncateAt.END);
        canvas.drawText(hintShown, 0, hintShown.length(), padH, top - hintPaint.ascent() + dp(2f), hintPaint);

        float y = top + dp(34f);
        if (shownIds.length == 0) {
            canvas.drawText("没有匹配的地图", padH, y - hintPaint.ascent() + dp(8f), hintPaint);
            return;
        }
        for (int i = 0; i < shownIds.length; i++) {
            int col = i % columns;
            int row = i / columns;
            float left = padH + col * (itemW + gap);
            float ctop = y + row * (itemH + gap);
            RectF r = rects[i];
            r.set(left, ctop, left + itemW, ctop + itemH);
            int save = canvas.saveLayerAlpha(r.left, r.top, r.right, r.bottom, on ? 255 : 110, Canvas.ALL_SAVE_FLAG);
            bgPaint.setShader(null);
            bgPaint.setColor(pressed == i ? StarTokens.alpha(StarTokens.BRAND, 0.32f)
                    : StarTokens.alpha(0xFFFFFFFF, 0.055f));
            canvas.drawRoundRect(r, dp(14f), dp(14f), bgPaint);
            bgPaint.setShader(new android.graphics.LinearGradient(0f, r.top, 0f, r.top + dp(20f),
                    new int[] { StarTokens.alpha(0xFFFFFFFF, 0.07f), 0x00FFFFFF }, null,
                    android.graphics.Shader.TileMode.CLAMP));
            canvas.drawRoundRect(r, dp(14f), dp(14f), bgPaint);
            bgPaint.setShader(null);
            borderPaint.setColor(pressed == i ? StarTokens.alpha(StarTokens.BRAND_SOFT, 0.8f)
                    : StarTokens.alpha(0xFFFFFFFF, 0.14f));
            canvas.drawRoundRect(new RectF(r.left + dp(0.5f), r.top + dp(0.5f),
                    r.right - dp(0.5f), r.bottom - dp(0.5f)), dp(13.5f), dp(13.5f), borderPaint);
            titlePaint.setColor(0xFFFBF9FF);
            String label = shownNames[i];
            float maxW = r.width() - dp(28f);
            CharSequence shown = TextUtils.ellipsize(label, titlePaint, maxW, TextUtils.TruncateAt.END);
            float textX = r.left + dp(14f);
            float baseY = r.centerY() - (titlePaint.descent() + titlePaint.ascent()) / 2f;
            canvas.drawText(shown, 0, shown.length(), textX, baseY, titlePaint);
            canvas.restoreToCount(save);
        }
    }

    private int hit(float x, float y) {
        for (int i = 0; i < shownIds.length; i++) {
            if (rects[i].contains(x, y)) return i;
        }
        return -1;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downInside = true;
                pressed = hit(event.getX(), event.getY());
                invalidate();
                return true;
            case MotionEvent.ACTION_MOVE:
                int hitNow = hit(event.getX(), event.getY());
                if (hitNow != pressed) {
                    pressed = hitNow;
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
                int idx = hit(event.getX(), event.getY());
                boolean click = downInside && idx >= 0 && idx == pressed;
                downInside = false;
                pressed = -1;
                invalidate();
                if (click) performClickFor(idx);
                return true;
            case MotionEvent.ACTION_CANCEL:
                downInside = false;
                pressed = -1;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private void performClickFor(int idx) {
        if (idx < 0 || idx >= shownIds.length) return;
        if (!enabled()) {
            Toast.makeText(context, "请先在「游戏功能」开启「地图传送」", Toast.LENGTH_SHORT).show();
            return;
        }
        if (gate != null) gate.teleport(shownIds[idx]);
    }
}
