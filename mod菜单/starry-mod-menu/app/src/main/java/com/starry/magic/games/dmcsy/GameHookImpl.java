package com.starry.magic.games.dmcsy;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.TextWatcher;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import android.widget.Toast;

import com.starry.magic.core.GameHook;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.util.ArrayList;
import java.util.List;

/**
 * 盗墓长生印 3.3.8（{@code com.beipai.csj.daomu}，game_id = {@code dmcsy}）—— GM 道具面板。
 *
 * <p>显隐：菜单「Toggle_道具添加」→ native 写 {@code files/dmcy_gm.txt}（"1"/"0"），本类每 500ms 读一次。
 * <p>添加：面板把 {@code "idx count"} 追加进 {@code files/dmcy_cmd.txt}，native tick 取走后
 * 在渲染线程调 {@code WuPin::SetWuPins}。
 * <p>按钮挂宿主 DecorView（{@code TYPE_APPLICATION_OVERLAY} 在本机被拒，无悬浮窗权限）。
 */
public final class GameHookImpl implements GameHook {

    private static final String TAG = "DMGm";
    private static final String PKG = "com.beipai.csj.daomu";
    private static final String CMD_FILE = "dmcy_cmd.txt";
    private static final String GM_FILE = "dmcy_gm.txt";
    private static final String ITEM_ASSET = "dmcy_items.txt";

    private static Activity sAct;
    private static View sFab;
    private static Handler sHandler;
    private static final List<int[]> sIdx = new ArrayList<>();
    private static final List<String> sNames = new ArrayList<>();

    @Override
    public void onActivityCreated(Activity activity) {
        if (!isTarget(activity)) return;
        sAct = activity;
        startWatch(activity);
    }

    @Override
    public String targetPackage() {
        return PKG;
    }

    private static boolean isTarget(Activity a) {
        return a != null && PKG.equals(a.getPackageName());
    }

    private static void startWatch(final Activity act) {
        if (sHandler != null) return;
        sHandler = new Handler(Looper.getMainLooper());
        sHandler.post(new Runnable() {
            @Override public void run() {
                try {
                    boolean on = readGmState(act);
                    if (on && sFab == null) addFab(act);
                    else if (!on && sFab != null) removeFab(act);
                } catch (Throwable t) {
                    Log.e(TAG, "watch failed", t);
                }
                sHandler.postDelayed(this, 500);
            }
        });
    }

    private static boolean readGmState(Context ctx) {
        FileInputStream in = null;
        try {
            File f = new File(ctx.getFilesDir(), GM_FILE);
            if (!f.exists()) return false;
            in = new FileInputStream(f);
            return in.read() == '1';
        } catch (Throwable t) {
            return false;
        } finally {
            try { if (in != null) in.close(); } catch (Throwable ignored) {}
        }
    }

    private static void addFab(final Activity act) {
        try {
            View decor = act.getWindow() == null ? null : act.getWindow().getDecorView();
            if (!(decor instanceof ViewGroup)) {
                Log.e(TAG, "decor not a ViewGroup");
                return;
            }
            final ViewGroup root = (ViewGroup) decor;
            final TextView tv = new TextView(act);
            tv.setText("GM");
            tv.setTextColor(Color.WHITE);
            tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
            tv.setGravity(Gravity.CENTER);
            GradientDrawable bg = new GradientDrawable();
            bg.setColor(0xDD2A6FDB);
            bg.setCornerRadius(dp(act, 22));
            tv.setBackground(bg);
            int size = (int) dp(act, 44);
            FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(size, size);
            lp.gravity = Gravity.TOP | Gravity.START;
            lp.leftMargin = (int) dp(act, 8);
            lp.topMargin = (int) dp(act, 140);
            root.addView(tv, lp);
            sFab = tv;
            tv.bringToFront();

            final float[] down = new float[2];
            final int[] base = new int[2];
            tv.setOnTouchListener(new View.OnTouchListener() {
                @Override public boolean onTouch(View v, MotionEvent e) {
                    FrameLayout.LayoutParams p = (FrameLayout.LayoutParams) v.getLayoutParams();
                    switch (e.getActionMasked()) {
                        case MotionEvent.ACTION_DOWN:
                            down[0] = e.getRawX(); down[1] = e.getRawY();
                            base[0] = p.leftMargin; base[1] = p.topMargin;
                            return true;
                        case MotionEvent.ACTION_MOVE:
                            p.leftMargin = base[0] + (int) (e.getRawX() - down[0]);
                            p.topMargin = base[1] + (int) (e.getRawY() - down[1]);
                            v.setLayoutParams(p);
                            return true;
                        case MotionEvent.ACTION_UP:
                            if (Math.abs(e.getRawX() - down[0]) < dp(act, 8)
                                    && Math.abs(e.getRawY() - down[1]) < dp(act, 8)) {
                                showPanel(act);
                            }
                            return true;
                    }
                    return false;
                }
            });
        } catch (Throwable t) {
            Log.e(TAG, "addFab failed", t);
        }
    }

    private static void removeFab(Activity act) {
        try {
            if (sFab != null && sFab.getParent() instanceof ViewGroup) {
                ((ViewGroup) sFab.getParent()).removeView(sFab);
            }
        } catch (Throwable t) {
            Log.e(TAG, "removeFab failed", t);
        } finally {
            sFab = null;
        }
    }

    private static float dp(Context c, float v) {
        return v * c.getResources().getDisplayMetrics().density;
    }

    private static void showPanel(final Activity act) {
        if (!sNames.isEmpty()) { buildDialog(act); return; }
        new Thread(new Runnable() {
            @Override public void run() {
                try {
                    InputStream in = act.getAssets().open(ITEM_ASSET);
                    BufferedReader br = new BufferedReader(new InputStreamReader(in, "UTF-8"));
                    String line;
                    while ((line = br.readLine()) != null) {
                        String[] p = line.split("\\|");
                        if (p.length < 3) continue;
                        sIdx.add(new int[]{Integer.parseInt(p[0].trim())});
                        sNames.add(p[2].trim());
                    }
                    br.close();
                } catch (Throwable t) {
                    Log.e(TAG, "items load failed", t);
                }
                act.runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (sNames.isEmpty()) {
                            Toast.makeText(act, "物品表读取失败", Toast.LENGTH_SHORT).show();
                            return;
                        }
                        buildDialog(act);
                    }
                });
            }
        }).start();
    }

    private static void buildDialog(final Activity act) {
        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) dp(act, 12);
        root.setPadding(pad, pad, pad, pad);

        final EditText search = new EditText(act);
        search.setHint("搜索道具（名称/ID）");
        search.setSingleLine(true);
        root.addView(search, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        final ListView list = new ListView(act);
        root.addView(list, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, (int) dp(act, 320)));

        LinearLayout row = new LinearLayout(act);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        final EditText qty = new EditText(act);
        qty.setText("999");
        qty.setSingleLine(true);
        qty.setInputType(android.text.InputType.TYPE_CLASS_NUMBER);
        row.addView(qty, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Button add = new Button(act);
        add.setText("添加选中");
        row.addView(add, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(row);

        final List<String> shown = new ArrayList<>(sNames);
        final List<Integer> shownIdx = new ArrayList<>();
        for (int[] a : sIdx) shownIdx.add(a[0]);
        final ArrayAdapter<String> adapter = new ArrayAdapter<>(act,
                android.R.layout.simple_list_item_1, shown);
        list.setAdapter(adapter);
        final int[] selected = {-1};

        list.setOnItemClickListener(new AdapterView.OnItemClickListener() {
            @Override public void onItemClick(AdapterView<?> parent, View view, int pos, long id) {
                selected[0] = shownIdx.get(pos);
                Toast.makeText(act, "选中 #" + selected[0] + " " + shown.get(pos), Toast.LENGTH_SHORT).show();
            }
        });

        search.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) {
                String q = s.toString().trim();
                shown.clear();
                shownIdx.clear();
                for (int i = 0; i < sNames.size(); i++) {
                    String n = sNames.get(i);
                    if (q.isEmpty() || n.contains(q) || String.valueOf(sIdx.get(i)[0]).equals(q)) {
                        shown.add(n);
                        shownIdx.add(sIdx.get(i)[0]);
                    }
                }
                adapter.notifyDataSetChanged();
            }
        });

        final AlertDialog dlg = new AlertDialog.Builder(act)
                .setTitle("GM 添加道具")
                .setView(root)
                .setNegativeButton("关闭", null)
                .create();
        add.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (selected[0] < 0) {
                    Toast.makeText(act, "先点一行选中道具", Toast.LENGTH_SHORT).show();
                    return;
                }
                int n;
                try { n = Integer.parseInt(qty.getText().toString().trim()); }
                catch (Throwable t) { n = 999; }
                if (n < 1) n = 1;
                if (n > 999999) n = 999999;
                boolean ok = writeCmd(act, selected[0], n);
                Toast.makeText(act, ok ? ("已提交 #" + selected[0] + " x" + n) : "写入失败",
                        Toast.LENGTH_SHORT).show();
            }
        });
        dlg.show();
    }

    private static boolean writeCmd(Context ctx, int idx, int count) {
        FileOutputStream fos = null;
        try {
            File f = new File(ctx.getFilesDir(), CMD_FILE);
            fos = new FileOutputStream(f, true);
            fos.write((idx + " " + count + "\n").getBytes("UTF-8"));
            fos.flush();
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "writeCmd failed", t);
            return false;
        } finally {
            try { if (fos != null) fos.close(); } catch (Throwable ignored) {}
        }
    }
}
