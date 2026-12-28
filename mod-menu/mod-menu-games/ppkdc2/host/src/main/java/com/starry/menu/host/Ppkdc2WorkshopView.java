package com.starry.menu.host;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.text.InputFilter;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;

import java.util.Map;

/** 跑跑卡丁车 定制2 创意工坊私有页面：最多 3 个快捷，每个含正常车速/氮气加速倍率与氮气延长秒数。 */
public final class Ppkdc2WorkshopView extends ScrollView {
    private static final int INK = 0xFFF5F3FF;
    private static final int INK2 = 0xFFC7C3E8;
    private static final int INK3 = 0xFF9E99C4;
    private static final int ACCENT = 0xFF8B5CF6;
    private static final int DANGER = 0xFFFF7A90;
    private final Ppkdc2MenuHost host;
    private final Context ctx;
    private final LinearLayout content;
    private final TextView notice;
    private final Card[] cards = new Card[4];
    private final Runnable listener = new Runnable() { @Override public void run() { refresh(); } };

    private final class Card {
        LinearLayout box;
        TextView status;
        Switch show;
        EditText normalInput;
        EditText nitroInput;
        EditText extendInput;
        EditText itemPctInput;
        Button itemBtn;
        Button itemApplyBtn;
        Button itemClearBtn;
        TextView itemSummary;
        LinearLayout itemPanel;
        int pickItemId;
        Button save;
        TextView error;
    }

    public Ppkdc2WorkshopView(Context context, Ppkdc2MenuHost host) {
        super(context);
        this.ctx = context;
        this.host = host;
        setFillViewport(true);
        setOverScrollMode(View.OVER_SCROLL_NEVER);
        setBackgroundColor(Color.TRANSPARENT);
        content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        int padH = dp(20), padV = dp(14);
        content.setPadding(padH, padV, padH, padV);
        addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));

        TextView title = new TextView(context);
        title.setText("快捷悬浮球");
        title.setTextColor(INK);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        content.addView(title);

        TextView subtitle = new TextView(context);
        subtitle.setText("最多 3 个快捷；同一时间只能开启一个。开启后优先使用快捷档位，关闭后恢复「游戏功能」默认配置。");
        subtitle.setTextColor(INK2);
        subtitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        subtitle.setLineSpacing(dp(2), 1f);
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        slp.topMargin = dp(4); slp.bottomMargin = dp(8);
        content.addView(subtitle, slp);

        notice = new TextView(context);
        notice.setTextColor(0xFFFFD166);
        notice.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        notice.setText("该功能等待后台放行后可用");
        notice.setVisibility(View.GONE);
        content.addView(notice, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));

        for (int i = 1; i <= 3; i++) cards[i] = buildCard(i);
        refresh();
        host.addShortcutListener(listener);
    }

    private int dp(float v) { return Math.round(v * ctx.getResources().getDisplayMetrics().density); }

    private GradientDrawable bg(int fill, int stroke, int radiusDp) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill);
        g.setCornerRadius(dp(radiusDp));
        g.setStroke(Math.max(1, dp(1)), stroke);
        return g;
    }

    private Card buildCard(final int idx) {
        final Card c = new Card();
        c.box = new LinearLayout(ctx);
        c.box.setOrientation(LinearLayout.VERTICAL);
        c.box.setPadding(dp(14), dp(12), dp(14), dp(12));
        c.box.setBackground(bg(0x1FFFFFFF, 0x33FFFFFF, 16));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(10);
        content.addView(c.box, lp);

        LinearLayout header = new LinearLayout(ctx);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView name = new TextView(ctx);
        name.setText("快捷" + idx);
        name.setTextColor(INK);
        name.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f);
        name.setTypeface(Typeface.DEFAULT_BOLD);
        header.addView(name, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        c.show = new Switch(ctx);
        c.show.setText("显示悬浮球");
        c.show.setTextColor(INK2);
        c.show.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        c.show.setChecked(host.isShortcutShown(idx));
        c.show.setOnCheckedChangeListener(new android.widget.CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(android.widget.CompoundButton buttonView, boolean isChecked) {
                host.setShortcutShown(idx, isChecked);
            }
        });
        header.addView(c.show);
        c.box.addView(header);

        c.status = new TextView(ctx);
        c.status.setTextColor(INK3);
        c.status.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        LinearLayout.LayoutParams stlp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        stlp.topMargin = dp(2); stlp.bottomMargin = dp(4);
        c.box.addView(c.status, stlp);

        c.normalInput = addInputRow(c.box, "正常车速", Ppkdc2MenuHost.formatHundredths(host.shortcutNormal(idx)), "x");
        c.nitroInput = addInputRow(c.box, "氮气加速", Ppkdc2MenuHost.formatHundredths(host.shortcutNitro(idx)), "x");
        c.extendInput = addInputRow(c.box, "氮气延长", Ppkdc2MenuHost.formatExtendHundredths(host.shortcutExtend(idx)), "秒");
        c.pickItemId = 0;
        c.itemBtn = addItemSelectRow(c.box, c);
        c.itemPctInput = addInputRow(c.box, "概率权重", "0", "%");
        LinearLayout itemBtnRow = new LinearLayout(ctx);
        itemBtnRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams ibRowLp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        ibRowLp.topMargin = dp(6);
        c.itemApplyBtn = new Button(ctx);
        c.itemApplyBtn.setText("应用");
        c.itemApplyBtn.setAllCaps(false);
        c.itemApplyBtn.setTextColor(Color.WHITE);
        c.itemApplyBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        c.itemApplyBtn.setBackground(bg(0xFF6D4DE8, 0x66C4B5FD, 18));
        c.itemClearBtn = new Button(ctx);
        c.itemClearBtn.setText("清空");
        c.itemClearBtn.setAllCaps(false);
        c.itemClearBtn.setTextColor(INK2);
        c.itemClearBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        c.itemClearBtn.setBackground(bg(0x22FFFFFF, 0x33FFFFFF, 18));
        LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f);
        half.rightMargin = dp(4);
        itemBtnRow.addView(c.itemApplyBtn, half);
        itemBtnRow.addView(c.itemClearBtn, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        c.box.addView(itemBtnRow, ibRowLp);
        c.itemSummary = new TextView(ctx);
        c.itemSummary.setTextColor(INK3);
        c.itemSummary.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        LinearLayout.LayoutParams sumLp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        sumLp.topMargin = dp(4);
        c.box.addView(c.itemSummary, sumLp);
        final int fi = idx;
        c.itemApplyBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { applyItemProb(fi, c); }
        });
        c.itemClearBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { clearItemProb(fi, c); }
        });
        updateItemSummary(idx, c);

        c.error = new TextView(ctx);
        c.error.setTextColor(DANGER);
        c.error.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        c.error.setVisibility(View.GONE);
        c.box.addView(c.error);

        c.save = new Button(ctx);
        c.save.setText("保存档位");
        c.save.setAllCaps(false);
        c.save.setTextColor(Color.WHITE);
        c.save.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        c.save.setBackground(bg(0xFF6D4DE8, 0x66C4B5FD, 18));
        c.save.setPadding(dp(14), dp(6), dp(14), dp(6));
        LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        blp.topMargin = dp(8);
        c.box.addView(c.save, blp);
        c.save.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { saveCard(idx, c); }
        });
        return c;
    }

    private EditText addInputRow(LinearLayout parent, String label, String valueText, String suffix) {
        LinearLayout row = new LinearLayout(ctx);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        rlp.topMargin = dp(6);
        TextView tv = new TextView(ctx);
        tv.setText(label);
        tv.setTextColor(INK2);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        row.addView(tv, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        EditText et = new EditText(ctx);
        et.setSingleLine(true);
        et.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL);
        et.setFilters(new InputFilter[] { new InputFilter.LengthFilter(5) });
        et.setText(valueText);
        et.setTextColor(INK);
        et.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        et.setGravity(Gravity.CENTER);
        et.setSelectAllOnFocus(true);
        et.setBackground(bg(0x33FFFFFF, 0x44FFFFFF, 10));
        et.setPadding(dp(8), dp(6), dp(8), dp(6));
        row.addView(et, new LinearLayout.LayoutParams(dp(86), dp(38)));
        TextView x = new TextView(ctx);
        x.setText(suffix);
        x.setTextColor(INK3);
        x.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        LinearLayout.LayoutParams xlp = new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        xlp.leftMargin = dp(4);
        row.addView(x, xlp);
        parent.addView(row, rlp);
        return et;
    }

    private String itemText(int id) {
        if (id <= 0) return "未选择";
        for (String[] it : StarlightCatalog.ITEM_PROB_ITEMS) {
            if (Integer.parseInt(it[0]) == id) return it[1] + " (" + id + ")";
        }
        return String.valueOf(id);
    }

    private Button addItemSelectRow(LinearLayout parent, final Card c) {
        LinearLayout row = new LinearLayout(ctx);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        rlp.topMargin = dp(6);
        TextView tv = new TextView(ctx);
        tv.setText("道具");
        tv.setTextColor(INK2);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        row.addView(tv, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        final Button b = new Button(ctx);
        b.setAllCaps(false);
        b.setText(itemText(c.pickItemId));
        b.setTextColor(INK);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        b.setBackground(bg(0x33FFFFFF, 0x44FFFFFF, 10));
        b.setPadding(dp(8), dp(4), dp(8), dp(4));
        row.addView(b, new LinearLayout.LayoutParams(dp(150), dp(38)));
        parent.addView(row, rlp);
        c.itemPanel = buildItemPanel(c);
        c.itemPanel.setVisibility(View.GONE);
        parent.addView(c.itemPanel);
        b.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (c.itemPanel != null) {
                    c.itemPanel.setVisibility(c.itemPanel.getVisibility() == View.VISIBLE ? View.GONE : View.VISIBLE);
                }
            }
        });
        return b;
    }

    private LinearLayout buildItemPanel(final Card c) {
        LinearLayout panel = new LinearLayout(ctx);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(8), dp(4), dp(8), dp(4));
        panel.setBackground(bg(0x22FFFFFF, 0x33FFFFFF, 10));
        LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        plp.topMargin = dp(4);
        panel.setLayoutParams(plp);
        addItemOption(panel, c, "未选择（使用游戏功能默认）", 0);
        for (String[] it : StarlightCatalog.ITEM_PROB_ITEMS) {
            addItemOption(panel, c, it[1] + " (" + it[0] + ")", Integer.parseInt(it[0]));
        }
        return panel;
    }

    private void addItemOption(LinearLayout panel, final Card c, final String label, final int id) {
        TextView tv = new TextView(ctx);
        tv.setText(label);
        tv.setTextColor(INK);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        tv.setPadding(dp(6), dp(8), dp(6), dp(8));
        tv.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                c.pickItemId = id;
                if (c.itemBtn != null) c.itemBtn.setText(itemText(id));
                if (c.itemPanel != null) c.itemPanel.setVisibility(View.GONE);
            }
        });
        panel.addView(tv, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
    }

    private void saveCard(int idx, Card c) {
        int nm = Ppkdc2MenuHost.parseHundredths(c.normalInput.getText().toString());
        int nt = Ppkdc2MenuHost.parseHundredths(c.nitroInput.getText().toString());
        int ne = Ppkdc2MenuHost.parseExtendHundredths(c.extendInput.getText().toString());
        if (nm < 100 || nt < 100 || ne < 0) {
            c.error.setText("正常车速/氮气加速需为 1.00–2.00，氮气延长需为 0.00–5.00（最多两位小数）");
            c.error.setVisibility(View.VISIBLE);
            return;
        }
        c.error.setVisibility(View.GONE);
        host.setShortcutValues(idx, nm, nt, ne);
        c.normalInput.setText(Ppkdc2MenuHost.formatHundredths(nm));
        c.nitroInput.setText(Ppkdc2MenuHost.formatHundredths(nt));
        c.extendInput.setText(Ppkdc2MenuHost.formatExtendHundredths(ne));
    }

    private String itemName(int id) {
        for (String[] it : StarlightCatalog.ITEM_PROB_ITEMS) {
            if (Integer.parseInt(it[0]) == id) return it[1];
        }
        return String.valueOf(id);
    }

    private void updateItemSummary(int idx, Card c) {
        if (c.itemSummary == null) return;
        if (!host.isItemProbFeatureAllowed()) {
            c.itemSummary.setText("道具概率功能未放行（后台已关闭）");
            return;
        }
        Map<Integer, Integer> m = host.shortcutItemProbs(idx);
        if (m == null || m.isEmpty()) {
            c.itemSummary.setText("未配置快捷道具概率（使用游戏功能默认配置）");
            return;
        }
        StringBuilder sb = new StringBuilder("已配置: ");
        boolean first = true;
        for (Map.Entry<Integer, Integer> e : m.entrySet()) {
            if (!first) sb.append("、");
            first = false;
            sb.append(itemName(e.getKey().intValue())).append(" ").append(e.getValue()).append("%");
        }
        c.itemSummary.setText(sb.toString());
    }

    private void applyItemProb(int idx, Card c) {
        if (!host.isItemProbFeatureAllowed()) {
            c.error.setText("道具概率功能未放行（后台已关闭）");
            c.error.setVisibility(View.VISIBLE);
            return;
        }
        if (c.pickItemId <= 0) {
            c.error.setText("请先点「道具」选择要设置的道具");
            c.error.setVisibility(View.VISIBLE);
            return;
        }
        String raw = c.itemPctInput.getText().toString().trim();
        if (!raw.matches("\\d{1,3}")) {
            c.error.setText("概率权重需为 0–100 的整数（0=移除该道具）");
            c.error.setVisibility(View.VISIBLE);
            return;
        }
        int pct = Integer.parseInt(raw);
        if (pct < 0 || pct > 100) {
            c.error.setText("概率权重需为 0–100 的整数（0=移除该道具）");
            c.error.setVisibility(View.VISIBLE);
            return;
        }
        c.error.setVisibility(View.GONE);
        host.setShortcutItemProb(idx, c.pickItemId, pct);
        c.itemPctInput.setText(String.valueOf(pct));
        updateItemSummary(idx, c);
    }

    private void clearItemProb(int idx, Card c) {
        host.clearShortcutItemProbs(idx);
        updateItemSummary(idx, c);
    }

    private void refresh() {
        boolean allowed = host.isShortcutFeatureAllowed();
        boolean ok = host.isShortcutFeatureAvailable();
        if (!allowed) {
            notice.setText("该功能等待后台放行后可用");
            notice.setVisibility(View.VISIBLE);
        } else if (!ok) {
            notice.setText("请先在「游戏功能」开启「快捷悬浮球」开关");
            notice.setVisibility(View.VISIBLE);
        } else {
            notice.setVisibility(View.GONE);
        }
        for (int i = 1; i <= 3; i++) {
            Card c = cards[i];
            if (c == null) continue;
            boolean shown = host.isShortcutShown(i);
            if (c.show.isChecked() != shown) c.show.setChecked(shown);
            if (!allowed) {
                c.status.setText("等待后台放行");
                c.status.setTextColor(0xFFFFD166);
            } else if (!ok) {
                c.status.setText("未启用 · 请先在「游戏功能」开启「快捷悬浮球」");
                c.status.setTextColor(0xFFFFD166);
            } else if (host.activeShortcut() == i) {
                c.status.setText("已开启 · 优先使用快捷" + i + "档位");
                c.status.setTextColor(0xFF5EEAD4);
            } else if (!shown) {
                c.status.setText("未显示悬浮球（配置已保存）");
                c.status.setTextColor(INK3);
            } else {
                c.status.setText("待机 · 点击悬浮球开启；关闭后恢复游戏功能默认配置");
                c.status.setTextColor(INK3);
            }
            c.show.setEnabled(ok);
            c.normalInput.setEnabled(ok);
            c.nitroInput.setEnabled(ok);
            c.extendInput.setEnabled(ok);
            boolean itemOk = ok && host.isItemProbFeatureAllowed();
            c.itemBtn.setEnabled(itemOk);
            c.itemPctInput.setEnabled(itemOk);
            c.itemApplyBtn.setEnabled(itemOk);
            c.itemClearBtn.setEnabled(itemOk);
            updateItemSummary(i, c);
            c.save.setEnabled(ok);
            c.box.setAlpha(ok ? 1.0f : 0.55f);
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        host.removeShortcutListener(listener);
        super.onDetachedFromWindow();
    }
}
