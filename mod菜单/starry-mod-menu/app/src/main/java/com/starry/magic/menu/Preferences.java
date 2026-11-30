package com.starry.magic.menu;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;

import com.starry.magic.auth.DeviceFingerprint;

import org.json.JSONObject;

import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * 功能/UI 偏好存储（唯一持久化层：SharedPreferences）
 *
 * 不再通过 JNI Changes() 双写 C 层；C 层状态仅由 ModBridge.nativeXxx 更新。
 *
 * Key 规则：featureNum (int) 转字符串。
 * featNum &lt; 50 为功能项（受「保存功能偏好」开关控制）；
 * featNum &gt;= 50 为 UI 设置（始终持久化）。
 */
public class Preferences {

    private static final String PREFS_NAME = "starry_magic_prefs";

    /**
     * 离线宽限（秒）—— 客户端本地判定「会话还有效」的窗口。
     *
     * <p>必须与服务端 {@code offline_cache_seconds} 同量级：服务端跑 86400 时客户端只给 600，
     * 会造成「断网 10 分钟后 H5/conch 补丁通道判死、native hook 还活着」的半死状态
     * （2026-11-11 查出的三处不一致）。
     *
     * <p>安全口径不变：本地值永远是**上限**而不是延长依据 —— 真正把功能打开的是
     * native 的票（{@code sgauth::apply()} 已验签并带 exp+45s 容忍），这里只决定
     * 「UI 与 JS 通道要不要继续认为自己在线」。夹上限防的是本地篡改，不是防服务端。
     */
    private static final int OFFLINE_GRACE_DEFAULT_SEC = 600;
    /** 本地可接受的最大宽限：1 天（= 服务端默认）。改这里必须同步 auth-server config.py。 */
    private static final int OFFLINE_GRACE_MAX_SEC = 86400;
    private static final String TAG = "StarryPrefs";
    private static final String KEY_PERSIST_FEATURES = "persist_features";
    private static final String KEY_DEVICE_ID = "auth_device_id";
    private static final String KEY_DEVICE_ID_VERSION = "auth_device_id_version";
    /** 设备号来源 cached|ssaid|v4|local（2026-10-04 云机存储链路裁决用） */
    private static final String KEY_DEVICE_ID_SOURCE = "auth_device_id_source";
    /** v5/v4 全不可用时的本地兜底号（只在无 SSAID/无 Build 字段的设备上出现） */
    private static final String KEY_DEVICE_ID_LOCAL = "auth_device_id_local";
    private static final String KEY_LEGACY_DEVICE_IDS = "auth_legacy_device_ids";
    /** 内存镜像：判定后立即可读，不必再落盘 */
    private static volatile String lastDeviceIdSource = "";
    private static final String KEY_AUTH_GAME_ID = "auth_game_id";
    private static final String KEY_AUTH_TOKEN = "auth_token";
    private static final String KEY_AUTH_CARD = "auth_card_key";
    private static final String KEY_AUTH_LAST_OK = "auth_last_ok_at";
    private static final String KEY_AUTH_CACHE_SEC = "auth_cache_sec";
    private static final String KEY_AUTH_EXPIRE = "auth_expire_at";
    private static final String KEY_AUTH_BOOTSTRAP = "auth_bootstrap_json";
    /** 服务端 HMAC 短票（功能放行依赖此票，而非仅 last_ok_at） */
    private static final String KEY_AUTH_GRANT = "auth_grant";
    private static final String KEY_AUTH_CARD_META = "auth_card_meta_json";
    /**
     * 2026-10-04：清档前留档。云机「第二次打开未授权」的根因之一是硬拒直接清档 ——
     * 用户既看不到证据也无法恢复。这里把被清的会话整体备一份（auth_backup_*），
     * 备份键不参与任何授权判定，只用于排障与「清档之后仍能回答刚才到底发生了什么」。
     */
    private static final String KEY_AUTH_BACKUP_PREFIX = "auth_backup_";
    private static final String KEY_AUTH_BACKUP_AT = "auth_backup_at";
    private static final String KEY_AUTH_BACKUP_REASON = "auth_backup_reason";
    /** 后台「卡密启用」：true 需卡密；false 仅需联网 bootstrap（旧键，现由 auth_mode 派生写回） */
    private static final String KEY_CARD_AUTH_REQUIRED = "auth_card_required";
    /** 登录模式：off / card / account（服务端 bootstrap.auth_mode 下发；旧机按上面的布尔键派生） */
    private static final String KEY_AUTH_MODE = "auth_mode";
    /**
     * 账号登录的账号信息 JSON（username / display_name / vip_level / vip_name / vip_exp_date）。
     * <b>密码绝不落盘</b>：写入前按白名单重建，见 {@link #saveAuthAccount(String)}。
     */
    private static final String KEY_AUTH_ACCOUNT_JSON = "auth_account_json";
    /** 后台游戏「启用」：false 时功能全关（设置 Tab 仍可用） */
    private static final String KEY_MENU_ENABLED = "auth_menu_enabled";
    /** 远程公告 once_device 已读 id 集合（key 沿用历史名 starry_ann_seen_v1，勿改以免丢已读状态） */
    private static final String KEY_ANN_SEEN = "starry_ann_seen_v1";
    /** 上次见到的功能列表指纹（只有它变了才清功能偏好，见 clearFeaturePrefsIfListChanged） */
    private static final String KEY_FEATURE_SIG = "feature_list_sig";
    /** 内置验证服务器（标准 CA HTTPS + 系统主机名校验）；改服务器只改这里 */
    public static final String DEFAULT_AUTH_BASE_URL = "https://auth.xgmfyx.cn";
    /** 登录模式取值：off=仅联网 / card=卡密 / account=账号密码 */
    public static final String AUTH_MODE_OFF = "off";
    public static final String AUTH_MODE_CARD = "card";
    public static final String AUTH_MODE_ACCOUNT = "account";
    private static final int UI_FEAT_MIN = 50;

    private static SharedPreferences sharedPreferences;
    private static Preferences instance;
    private static Context appContext;

    private Preferences(Context context) {
        // attachBaseContext 阶段 getApplicationContext() 可能仍为 null，直接用传入 Context
        Context store = context.getApplicationContext();
        if (store == null) {
            store = context;
        }
        sharedPreferences = store.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
    }

    public static synchronized Preferences with(Context context) {
        if (instance == null) {
            Context ctx = null;
            if (context != null) {
                ctx = context.getApplicationContext();
                if (ctx == null) {
                    ctx = context;
                }
            } else {
                ctx = appContext;
            }
            if (ctx == null) {
                throw new IllegalStateException("Preferences 未初始化：请先调用 Preferences.with(context)");
            }
            Context app = ctx.getApplicationContext();
            appContext = app != null ? app : ctx;
            instance = new Preferences(ctx);
        }
        return instance;
    }

    public static boolean isPersistFeatures() {
        with(null);
        return sharedPreferences.getBoolean(KEY_PERSIST_FEATURES, true);
    }

    public static void setPersistFeatures(boolean enabled) {
        with(null);
        sharedPreferences.edit().putBoolean(KEY_PERSIST_FEATURES, enabled).apply();
        if (!enabled) {
            clearFeaturePrefs();
        }
    }

    /** 清除全部偏好（含 UI），用于换游戏/换功能列表后丢掉旧 key */
    public static void clearAllPrefs() {
        with(null);
        sharedPreferences.edit().clear().apply();
    }

    /** 清除功能项偏好（保留 UI 设置、persist 开关与 auth_*） */
    public static void clearFeaturePrefs() {
        with(null);
        SharedPreferences.Editor editor = sharedPreferences.edit();
        for (String key : sharedPreferences.getAll().keySet()) {
            if (KEY_PERSIST_FEATURES.equals(key)) continue;
            if (key != null && key.startsWith("auth_")) continue;
            try {
                int num = Integer.parseInt(key);
                if (num < UI_FEAT_MIN) editor.remove(key);
            } catch (NumberFormatException ignored) {
                // 非数字且非 auth_ 的历史脏 key 不在此清理，避免误删
            }
        }
        editor.apply();
    }

    /**
     * 功能列表**确实变化**时才清功能偏好。
     *
     * <p>为什么不能每次构造都清（2026-10-07 炁术行者实测事故）：{@code ModBridge}
     * 每次构造（菜单浮层每次重开都会新建）都调 {@link #clearFeaturePrefs()}，会把玩家
     * 刚拖的滑块值立刻抹掉。走 native hook 的游戏无感（值在 so 里），但 H5/JS 补丁是
     * 经 {@code StarryH5.getState()} 读这里的偏好取值的 —— 现象是「拖完滑块游戏没反应」。
     *
     * @param sig 当前功能列表指纹；空串 = 读不到（此时保留偏好，宁可不更新也不误清，
     *            因为清了之后玩家上一次的设置再也回不来）
     */
    public static void clearFeaturePrefsIfListChanged(String sig) {
        with(null);
        String s = canonSig(sig);
        if (s.length() == 0) {
            return;
        }
        String prev = canonSig(sharedPreferences.getString(KEY_FEATURE_SIG, ""));
        if (s.equals(prev)) {
            return;
        }
        clearFeaturePrefs();
        sharedPreferences.edit().putString(KEY_FEATURE_SIG, s).apply();
        Log.i(TAG, "功能列表变化 → 已清功能偏好；prev=[" + prev + "] new=[" + s + "]");
    }

    /**
     * 指纹规范化：去掉全部空白字符后再比较/落盘。
     *
     * <p>2026-10-07 炁术行者实测：某些 ROM 的偏好 XML 往返会给字符串补尾随空白
     * （实测末尾多出 4 个空格），直接 {@code equals} 会把「同一份列表」判成「变了」，
     * 于是每次启动都清一遍功能偏好 —— 玩家刚拖的滑块值永远存不住，H5/JS 补丁
     * 读到的永远是 0（现象：拖了滑块游戏没反应）。
     */
    private static String canonSig(String s) {
        if (s == null) {
            return "";
        }
        StringBuilder sb = new StringBuilder(s.length());
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                continue;
            }
            sb.append(c);
        }
        return sb.toString();
    }

    private static boolean shouldWrite(int featureNum) {
        if (featureNum >= UI_FEAT_MIN) return true;
        return isPersistFeatures();
    }

    // ===== 写入（仅 SharedPreferences，不调 JNI）=====

    public static void changeFeatureBool(String featureName, int featureNum, boolean enabled) {
        if (!shouldWrite(featureNum)) return;
        with(null).writeBoolean(featureNum, enabled);
    }

    public static void changeFeatureInt(String featureName, int featureNum, int value) {
        if (!shouldWrite(featureNum)) return;
        with(null).writeInt(featureNum, value);
    }

    public static void changeFeatureString(String featureName, int featureNum, String text) {
        if (!shouldWrite(featureNum)) return;
        with(null).writeString(featureNum, text);
    }

    public static void changeFeatureLong(String featureName, int featureNum, long value) {
        if (!shouldWrite(featureNum)) return;
        with(null).writeLong(featureNum, value);
    }

    // ===== 读取 =====

    public static int loadPrefInt(int featureNum) {
        return with(null).readInt(featureNum);
    }

    public static boolean loadPrefBool(int featureNum, boolean def) {
        return with(null).readBoolean(featureNum, def);
    }

    public static String loadPrefString(int featureNum) {
        return with(null).readString(featureNum);
    }

    public static long loadPrefLong(int featureNum) {
        return with(null).readLong(featureNum);
    }

    public static boolean contains(int featureNum) {
        with(null);
        return sharedPreferences.contains(String.valueOf(featureNum));
    }

    /**
     * 导出全部偏好为 JSON（调试/迁移用；原「HTML 页面启动恢复」的用途已随 HTML 菜单废弃）。
     * 布尔/数字/字符串原样输出；另含 persist_features。
     */
    public static String exportJSON() {
        with(null);
        JSONObject obj = new JSONObject();
        try {
            obj.put(KEY_PERSIST_FEATURES, isPersistFeatures());
            Map<String, ?> all = sharedPreferences.getAll();
            for (Map.Entry<String, ?> e : all.entrySet()) {
                if (KEY_PERSIST_FEATURES.equals(e.getKey())) continue;
                Object v = e.getValue();
                if (v instanceof Boolean) obj.put(e.getKey(), (Boolean) v);
                else if (v instanceof Integer) obj.put(e.getKey(), (Integer) v);
                else if (v instanceof Long) obj.put(e.getKey(), (Long) v);
                else if (v instanceof String) obj.put(e.getKey(), (String) v);
                else if (v instanceof Float) obj.put(e.getKey(), ((Float) v).doubleValue());
            }
        } catch (Exception ignored) {}
        return obj.toString();
    }

    // ===== 底层读写 =====

    public void writeInt(int key, int value) {
        String k = String.valueOf(key);
        // 先 remove：避免同 key 曾是 boolean/string 导致后续 getInt ClassCast
        sharedPreferences.edit().remove(k).putInt(k, value).apply();
    }

    public void writeBoolean(int key, boolean value) {
        String k = String.valueOf(key);
        sharedPreferences.edit().remove(k).putBoolean(k, value).apply();
    }

    public void writeString(int key, String value) {
        String k = String.valueOf(key);
        sharedPreferences.edit().remove(k).putString(k, value == null ? "" : value).apply();
    }

    public void writeLong(int key, long value) {
        String k = String.valueOf(key);
        sharedPreferences.edit().remove(k).putLong(k, value).apply();
    }

    public int readInt(int key) {
        String k = String.valueOf(key);
        try {
            return sharedPreferences.getInt(k, 0);
        } catch (ClassCastException e) {
            // 读取绝不删数据：类型不符只回默认值（2026-10-07 炁术行者事故：
            // 旧实现在此 remove，误读一次就把玩家刚拖的滑块值抹掉）
            return 0;
        }
    }

    public boolean readBoolean(int key, boolean def) {
        String k = String.valueOf(key);
        try {
            return sharedPreferences.getBoolean(k, def);
        } catch (ClassCastException e) {
            // 同上：绝不在读取路径删键
            return def;
        }
    }

    public String readString(int key) {
        String k = String.valueOf(key);
        try {
            return sharedPreferences.getString(k, "");
        } catch (ClassCastException e) {
            return "";
        }
    }

    public long readLong(int key) {
        String k = String.valueOf(key);
        try {
            return sharedPreferences.getLong(k, 0L);
        } catch (ClassCastException e) {
            return 0L;
        }
    }

    public void clearAll() {
        sharedPreferences.edit().clear().apply();
    }

    // ===== 网络验证会话 =====

    /**
     * 设备标识解析（2026-10-04 云机修复 · 「存了不认」主因）。
     *
     * <p>旧实现（v5 起）每次都采集 SSAID 重算，<b>只把持久化的 cached 丢进
     * legacyCandidates()</b>，返回值永远是当次采集值 ⇒ 一旦 SSAID 漂移（云实例重建、
     * ROM 抹 ANDROID_ID、虚拟化实例不固定），本地「存了却认不出自己」：
     * 本地 grant 的设备字段与当次 device 不等（`MainModern.cpp:143` 直接判否）、
     * 心跳被判「会话与设备不匹配」⇒ 客户端当权威硬拒 ⇒ 清存档 ⇒ 菜单未授权。
     *
     * <p>现在的裁决顺序：
     * <ol>
     *   <li><b>cached 权威</b>：本地已存的合法 {@code auth_device_id} 直接作为结果返回，
     *       不再采集、不再覆盖（存了就必须用），且此路径零 I/O 零 su 调用；</li>
     *   <li>无缓存才采集：v5（SSAID）→ v4（Build 字段）；</li>
     *   <li>都不行退本地兜底号（source=local），<b>绝不抛异常</b>——旧实现在
     *       {@code :292} 抛 IllegalStateException，云机上等于整条授权链路直接崩。</li>
     * </ol>
     */
    public static String getOrCreateDeviceId() {
        // ★ 2026-10-28 修复（绿梦真机「点悬浮球即卡死闪退」，证据 /data/anr/trace_02）：
        //   本方法原为 static synchronized，第 2/2b/3 步的 legacyCandidates() 会调
        //   DeviceFingerprint 的 su 兜底（Runtime.exec）。KernelSU 未授权机型上 su 不返回
        //   ⇒ 类锁被钉死 ⇒ 主线程 showMenuNative → Preferences.with() 永久 BLOCKED
        //   ⇒ 输入派发超时 ANR ⇒ 系统杀进程。
        //   现在：锁内只读已存值（零外呼），所有采集（可能 exec su）与落盘都在锁外做。
        String cached;
        String ver;
        synchronized (Preferences.class) {
            with(null);
            cached = sharedPreferences.getString(KEY_DEVICE_ID, "");
            ver = sharedPreferences.getString(KEY_DEVICE_ID_VERSION, "");
        }

        // 1) 存了就必须认：持久化值即权威，绝不因当次重算而漂移
        if (DeviceFingerprint.isValidDevId(cached)) {
            markDeviceIdSource("cached", ver == null ? "" : ver);
            return cached;
        }
        return resolveDeviceIdSlow(cached);
    }

    /**
     * 无缓存时的采集路径：<b>锁外执行</b>（可能 exec su / 慢 IO / 落盘）。
     * 任何新增采集逻辑都必须留在这里，禁止搬回 synchronized 区。
     */
    private static String resolveDeviceIdSlow(String cached) {
        // 诊断留痕（2026-10-30）：这条慢路径会碰 su，是「登录点了没反应」的嫌疑卡点，逐段打点
        Log.i(TAG, "设备号采集开始（无有效缓存，走慢路径）");
        // 2) 首次定身份：v5 优先
        String stable = DeviceFingerprint.get(appContext);
        Log.i(TAG, "step2 ssaid=" + (DeviceFingerprint.isValidDevId(stable) ? stable : "invalid"));
        if (DeviceFingerprint.isValidDevId(stable)) {
            saveDeviceId(stable, DeviceFingerprint.VERSION,
                    legacyCandidatesWithTimeout(cached, stable), "ssaid");
            Log.i(TAG, "step2 身份已落盘 → 开始写 seed");
            DeviceFingerprint.writeSeed(appContext, stable);
            Log.i(TAG, "step2 seed 写完 → 设备号定案");
            return stable;
        }

        // 2b) SSAID 不可用：v4（Build 字段）兜底
        String v4 = DeviceFingerprint.getV4();
        if (DeviceFingerprint.isValidDevId(v4)) {
            saveDeviceId(v4, DeviceFingerprint.VERSION_LEGACY_V4,
                    legacyCandidatesWithTimeout(cached, v4), "v4");
            DeviceFingerprint.writeSeed(appContext, v4);
            return v4;
        }

        // 3) 终局兜底：本地随机号（不抛异常）
        Log.w(TAG, "v5/v4 均不可用 → 使用本地兜底设备号 source=local");
        String local = localFallbackDeviceId();
        saveDeviceId(local, DeviceFingerprint.VERSION_LOCAL,
                legacyCandidatesWithTimeout(cached, local), "local");
        return local;
    }

    /** legacy 采集的总预算（毫秒）。含 su 兜底，超时就用空集合落盘，绝不阻塞调用方。 */
    private static final long LEGACY_PROBE_BUDGET_MS = 2500L;

    /**
     * 在<b>独立线程</b>里跑 {@link #legacyCandidates}，最多等 {@link #LEGACY_PROBE_BUDGET_MS}。
     *
     * <p>★ 2026-10-28 补的第二道闸：`su` 的 fork 在本进程里可能是 kernel D 态
     * （`kernel_clone`），连 `destroyForcibly()` 都杀不掉 ⇒ 单靠进程内超时仍可能让
     * 「等采集」这条链路永远不返回。这里把整段采集挪到旁路线程，超时即放弃 legacy 列表
     * （只作服务端绑定迁移的候选，缺失不影响本轮身份落盘），保证设备号一定被存下来、
     * 后续调用走 cached 快路径、不再碰 su。
     */
    private static LinkedHashSet<String> legacyCandidatesWithTimeout(String cached, String preferred) {
        final LinkedHashSet<String> out = new LinkedHashSet<>();
        final Object lock = new Object();
        final boolean[] done = {false};
        Thread probe = new Thread(new Runnable() {
            @Override
            public void run() {
                LinkedHashSet<String> r = null;
                try {
                    r = legacyCandidates(cached, preferred);
                } catch (Throwable ignored) {
                }
                synchronized (lock) {
                    if (r != null) out.addAll(r);
                    done[0] = true;
                    lock.notifyAll();
                }
            }
        }, "starry-legacy-probe");
        probe.setDaemon(true);
        probe.start();
        synchronized (lock) {
            long deadline = System.currentTimeMillis() + LEGACY_PROBE_BUDGET_MS;
            while (!done[0]) {
                long left = deadline - System.currentTimeMillis();
                if (left <= 0) break;
                try {
                    lock.wait(left);
                } catch (InterruptedException e) {
                    break;
                }
            }
        }
        if (!done[0]) {
            Log.w(TAG, "legacy 采集超时（" + LEGACY_PROBE_BUDGET_MS
                    + "ms，多数是 su 兜底卡住）→ 本次先落盘主身份，legacy 留空");
            return new LinkedHashSet<>();
        }
        return out;
    }

    /** 只在来源标记变化时落盘（cached 快路径：零 I/O）。 */
    private static synchronized void markDeviceIdSource(String source, String version) {
        lastDeviceIdSource = source;
        String cur = sharedPreferences.getString(KEY_DEVICE_ID_SOURCE, "");
        if (source.equals(cur)) return;
        SharedPreferences.Editor ed = sharedPreferences.edit()
                .putString(KEY_DEVICE_ID_SOURCE, source);
        if (version != null && !version.isEmpty()) {
            ed.putString(KEY_DEVICE_ID_VERSION, version);
        }
        commitChecked(ed, KEY_DEVICE_ID_SOURCE, source);
    }

    /** 设备号来源 cached|ssaid|v4|local；供 [auth] 存储链路裁决日志。 */
    public static String getDeviceIdSource() {
        String s = lastDeviceIdSource;
        if (s != null && !s.isEmpty()) return s;
        with(null);
        String stored = sharedPreferences.getString(KEY_DEVICE_ID_SOURCE, "");
        return stored == null ? "" : stored;
    }

    /** 本包授权存档 XML 绝对路径（排障日志用，不含敏感值）。 */
    public static String getStorePath() {
        try {
            with(null);
            String dir = appContext.getApplicationInfo().dataDir;
            return new File(dir, "shared_prefs/" + PREFS_NAME + ".xml").getAbsolutePath();
        } catch (Throwable t) {
            return "shared_prefs/" + PREFS_NAME + ".xml";
        }
    }

    /** 本地兜底设备号：同一安装内稳定（持久化），仅作 v5/v4 均缺失时的最后手段。 */
    private static synchronized String localFallbackDeviceId() {
        String stored = sharedPreferences.getString(KEY_DEVICE_ID_LOCAL, "");
        if (DeviceFingerprint.isValidDevId(stored)) return stored;
        String raw = java.util.UUID.randomUUID().toString().replace("-", "");
        String id = "dev_" + raw + raw.substring(0, 8);
        commitChecked(sharedPreferences.edit().putString(KEY_DEVICE_ID_LOCAL, id),
                KEY_DEVICE_ID_LOCAL, id);
        return id;
    }

    /** 已存 grant 里的设备字段（grant 格式 `1|device|game|exp|menu|card|kid.sig`）；无则空串。
     *  这是服务端亲自签发过的设备号 ⇒ 一定是服务端认识的身份，最适合当迁移候选。 */
    public static String grantDeviceId() {
        with(null);
        String grant = sharedPreferences.getString(KEY_AUTH_GRANT, "");
        if (grant == null || grant.isEmpty()) return "";
        int dot = grant.lastIndexOf('.');
        String body = dot > 0 ? grant.substring(0, dot) : grant;
        String[] parts = body.split("\\|");
        if (parts.length < 2) return "";
        String dev = parts[1] == null ? "" : parts[1].trim();
        return DeviceFingerprint.isValidDevId(dev) ? dev : "";
    }

    /** 已存 grant 里的设备字段是否等于给定设备号（纯解析，判否只影响日志/自愈决策）。 */
    public static boolean grantDeviceMatches(String deviceId) {
        String dev = grantDeviceId();
        return !dev.isEmpty() && deviceId != null && dev.equals(deviceId);
    }

    public static boolean hasStoredGrant() {
        with(null);
        String grant = sharedPreferences.getString(KEY_AUTH_GRANT, "");
        return grant != null && !grant.isEmpty();
    }

    private static LinkedHashSet<String> legacyCandidates(String cached, String preferred) {
        LinkedHashSet<String> legacy = new LinkedHashSet<>();
        legacy.addAll(getLegacyDeviceIds());
        if (DeviceFingerprint.isValidDevId(cached)) legacy.add(cached);
        String fromGrant = grantDeviceId();
        if (!fromGrant.isEmpty()) legacy.add(fromGrant);
        legacy.addAll(DeviceFingerprint.getLegacyIds(appContext));
        legacy.remove(preferred);
        return legacy;
    }
    private static synchronized void saveDeviceId(String id, String version, Set<String> legacy, String source) {
        with(null);
        String curId = sharedPreferences.getString(KEY_DEVICE_ID, "");
        String curVer = sharedPreferences.getString(KEY_DEVICE_ID_VERSION, "");
        String curSrc = sharedPreferences.getString(KEY_DEVICE_ID_SOURCE, "");
        Set<String> curLegacy = sharedPreferences.getStringSet(KEY_LEGACY_DEVICE_IDS, null);
        boolean sameLegacy = (curLegacy == null && (legacy == null || legacy.isEmpty()))
                || (curLegacy != null && legacy != null && curLegacy.equals(legacy));
        if (id.equals(curId) && version.equals(curVer) && source.equals(curSrc) && sameLegacy) {
            lastDeviceIdSource = source;  // 值未变：不落盘
            return;
        }
        saveLegacyDeviceIds(legacy);
        SharedPreferences.Editor ed = sharedPreferences.edit()
                .putString(KEY_DEVICE_ID, id)
                .putString(KEY_DEVICE_ID_VERSION, version)
                .putString(KEY_DEVICE_ID_SOURCE, source);
        commitChecked(ed, KEY_DEVICE_ID, id);
        lastDeviceIdSource = source;
    }

    /**
     * 授权类键必须<b>同步</b>落盘（commit）+ 写后回读校验。
     *
     * <p>旧实现在 {@code :309} device_id、（legacy）{@code :328}、token/card {@code :576}、
     * grant {@code :488}、bootstrap/card_meta {@code :420/:433} 全用 {@code apply()}：
     * 异步刷盘，云机/低端机上进程被回收时可能还没落盘 ⇒ 下一次打开「像没存过」。
     * 这里改为 commit + 回读，失败重试一次并留日志。
     */
    private static boolean commitChecked(SharedPreferences.Editor ed, String verifyKey,
                                        Object expect) {
        try {
            if (!ed.commit()) {
                Log.w(TAG, "commit failed key=" + verifyKey + " retry");
                if (!ed.commit()) {
                    Log.e(TAG, "commit FAILED after retry key=" + verifyKey);
                    return false;
                }
            }
        } catch (Throwable t) {
            Log.e(TAG, "commit threw key=" + verifyKey, t);
            return false;
        }
        try {
            Object got = sharedPreferences.getAll().get(verifyKey);
            if (expect == null) {
                // expect=null 语义：该键应当已被移除
                if (got != null) {
                    Log.e(TAG, "remove not applied key=" + verifyKey + " got=" + got);
                    return false;
                }
                return true;
            }
            if (!expect.equals(got)) {
                Log.e(TAG, "write-back mismatch key=" + verifyKey
                        + " expect=" + expect + " got=" + got);
                return false;
            }
        } catch (Throwable ignored) {
        }
        return true;
    }

    /** v5 首次登录时上报的旧 ID 候选；服务端只在卡密当前绑定命中时接受迁移。
     *  2026-10-04 补充：把「已存 grant 里的设备号」也算候选 —— 那是服务端亲自签发过的身份，
     *  云机指纹漂移时正是它躺在卡密绑定上，不带它自愈必然 403（实测：缺这条时 login 报
     *  「卡密已绑定其他设备」）。 */
    public static List<String> getLegacyDeviceIds() {
        with(null);
        LinkedHashSet<String> all = new LinkedHashSet<>();
        Set<String> stored = sharedPreferences.getStringSet(KEY_LEGACY_DEVICE_IDS, null);
        if (stored != null) all.addAll(stored);
        String fromGrant = grantDeviceId();
        if (!fromGrant.isEmpty()) all.add(fromGrant);
        return new ArrayList<>(all);
    }

    private static void saveLegacyDeviceIds(Set<String> ids) {
        LinkedHashSet<String> clean = new LinkedHashSet<>();
        if (ids != null) {
            for (String id : ids) {
                if (DeviceFingerprint.isValidDevId(id)) clean.add(id);
                if (clean.size() >= 24) break;
            }
        }
        commitChecked(sharedPreferences.edit().putStringSet(KEY_LEGACY_DEVICE_IDS, clean),
                KEY_LEGACY_DEVICE_IDS, clean);
    }

    /**
     * 内置验证服务器地址：固定域名，不读任何持久化配置、不接受外部改写。
     * 2026-11-21 迁移收口：旧的「自签 IP 端点 + prefs 覆盖 + 存量值迁移」三件一并删除；
     * 旧键 `auth_base_url` 不再读取（存量值留在旧机器上也不会生效）。
     */
    public static String getAuthBaseUrl() {
        return DEFAULT_AUTH_BASE_URL;
    }

    /**
     * 登录模式：off / card / account。
     *
     * <p>新键 {@code auth_mode} 优先（服务端 bootstrap.auth_mode 下发）；旧机没有该键时按旧布尔
     * {@code auth_card_required} 派生（true→card，false→off），保证升级后行为不变。
     * 2026-11-23（lead 定）：默认按「关卡密」——首启/未联网前不显示账号 Tab、不放功能。
     */
    public static String getAuthMode() {
        with(null);
        String mode = sharedPreferences.getString(KEY_AUTH_MODE, "");
        if (mode != null) {
            mode = mode.trim();
            if (AUTH_MODE_OFF.equals(mode) || AUTH_MODE_CARD.equals(mode)
                    || AUTH_MODE_ACCOUNT.equals(mode)) {
                return mode;
            }
        }
        return sharedPreferences.getBoolean(KEY_CARD_AUTH_REQUIRED, false)
                ? AUTH_MODE_CARD : AUTH_MODE_OFF;
    }

    /** 写 auth_mode；同时把旧布尔键派生写回（account 也属「要登录」），供旧调用点兼容。 */
    public static void setAuthMode(String mode) {
        with(null);
        String v = AUTH_MODE_OFF;
        if (AUTH_MODE_CARD.equals(mode)) {
            v = AUTH_MODE_CARD;
        } else if (AUTH_MODE_ACCOUNT.equals(mode)) {
            v = AUTH_MODE_ACCOUNT;
        }
        commitChecked(sharedPreferences.edit()
                        .putString(KEY_AUTH_MODE, v)
                        .putBoolean(KEY_CARD_AUTH_REQUIRED, !AUTH_MODE_OFF.equals(v)),
                KEY_AUTH_MODE, v);
    }

    /** 是否卡密登录模式（旧调用点语义保持不变）。 */
    public static boolean isCardAuthRequired() {
        return AUTH_MODE_CARD.equals(getAuthMode());
    }

    /** 是否账号密码登录模式。 */
    public static boolean isAccountAuthRequired() {
        return AUTH_MODE_ACCOUNT.equals(getAuthMode());
    }

    /** 是否无需登录（仅联网 bootstrap + grant）。 */
    public static boolean isAuthModeOff() {
        return AUTH_MODE_OFF.equals(getAuthMode());
    }

    /** @deprecated 用 {@link #setAuthMode(String)}；true→card，false→off。 */
    public static void setCardAuthRequired(boolean required) {
        setAuthMode(required ? AUTH_MODE_CARD : AUTH_MODE_OFF);
    }

    public static boolean isMenuEnabled() {
        with(null);
        return sharedPreferences.getBoolean(KEY_MENU_ENABLED, true);
    }

    public static void setMenuEnabled(boolean enabled) {
        with(null);
        sharedPreferences.edit().putBoolean(KEY_MENU_ENABLED, enabled).apply();
    }

    /**
     * 后台单项功能门控（bootstrap.features[].enabled）。
     * 列表为空或不含该 feat_num → 放行（语义沿用旧 HTML 版 AuthState.featureEnabled）。
     */
    public static boolean isServerFeatureEnabled(int featNum) {
        if (featNum >= UI_FEAT_MIN) return true;
        try {
            JSONObject boot = new JSONObject(getAuthBootstrapJson());
            org.json.JSONArray list = boot.optJSONArray("features");
            if (list == null || list.length() == 0) return true;
            for (int i = 0; i < list.length(); i++) {
                JSONObject f = list.optJSONObject(i);
                if (f == null) continue;
                if (f.optInt("feat_num", -1) != featNum) continue;
                return f.optBoolean("enabled", true);
            }
            return true;
        } catch (Exception e) {
            return true;
        }
    }

    /** 功能是否允许执行：游戏启用 + 短票存在 + 时间窗（最终以 Native 验签为准） */
    public static boolean isFeaturesAllowed() {
        if (!isMenuEnabled()) return false;
        if (!isAuthSessionValid()) return false;
        return isValidGrant(getAuthGrant());
    }

    /**
     * 这张「票」是否**像一张 v2 票** —— 只做格式预筛，**不验签**；密码学一律由 native 完成。
     *
     * <p>2026-11-21：判据由「任意非空且非 null 字符串」收紧为「必须是 v2 正向前缀」。
     * 依据：v1(HMAC) 与 v3(载荷钥) 已在服务端与 native 双侧退役，native 的 apply() 对
     * 非 {@code 2|} 前缀一律在验签前 return 0（见 SgAuth.h）。旧判据只黑名单排除 {@code 1|}/{@code 3|}，
     * 其余任何脏值都会被当成票送进 native ⇒ 日志 {@code [V2] r=0} 而 UI 已显示登录成功。
     * 这类「假票」现在在这一层一次性拦掉；段数、掩码、签名长度仍由 native 校验。
     *
     * <p>历史依据（保留）：服务端曾对未登记载荷的游戏返回 {@code "grant3": null}，
     * Android 的 {@code JSONObject.optString} 会把它变成字符串 {@code "null"}，旧实现当票交出
     * （小米真机 2026-10-27 实测 m039 轮）。该形态也被下面的 {@code "null"} 判定拦掉。
     */
    public static boolean isValidGrant(String grant) {
        if (grant == null) return false;
        String s = grant.trim();
        if (s.isEmpty()) return false;
        if ("null".equalsIgnoreCase(s)) return false;
        // 正向形态：只认 v2（2|device|game|exp|mask|kid.<hex>）。
        // 只判前缀，不判段数/签名长度 —— 那是 native 的职责，避免这里改变「有效 v2 格式」的定义。
        return s.startsWith("2|");
    }

    /** 取本次响应里的 **v2 票**（grant2）——全端唯一入口。
     *
     *  <p>2026-11-04 起 v3（grant3，载荷密钥 kx）与 v1（grant，HMAC）都不再取用；
     *  2026-11-21 服务端三处签发（login / heartbeat / bootstrap）也只发 grant2。
     *  旧注释里「grant2 与 grant3 是同一次登录双签出来的」已失效，随本轮一并删除。 */
    public static String pickGrant(org.json.JSONObject data) {
        if (data == null) return "";
        String[] order = {"grant2"};
        for (int i = 0; i < order.length; i++) {
            try {
                String g = data.optString(order[i], "");
                if (isValidGrant(g)) return g.trim();
            } catch (Throwable ignored) {
            }
        }
        return "";
    }

    public static String getAuthGrant() {
        with(null);
        String g = sharedPreferences.getString(KEY_AUTH_GRANT, "");
        // isValidGrant 现在只认 v2 正向前缀 ⇒ 历史落盘的 "null"、v1("1|…")、v3("3|…")
        // 以及任何非 v2 脏值都判空，让上层重新取票；原来单列的黑名单因此冗余，删除。
        if (!isValidGrant(g)) return "";
        // 返回去掉首尾空白的票：native 按最后一个 '.' 切签名，尾随空白会让签名长度校验失败。
        return g.trim();
    }

    public static String getAuthExpireAt() {
        with(null);
        return sharedPreferences.getString(KEY_AUTH_EXPIRE, "");
    }

    public static String getAuthToken() {
        with(null);
        return sharedPreferences.getString(KEY_AUTH_TOKEN, "");
    }

    public static String getAuthCardKey() {
        with(null);
        return sharedPreferences.getString(KEY_AUTH_CARD, "");
    }

    public static String getAuthBootstrapJson() {
        with(null);
        String s = sharedPreferences.getString(KEY_AUTH_BOOTSTRAP, "{}");
        return s == null || s.isEmpty() ? "{}" : s;
    }

    public static void saveBootstrapJson(String bootstrapJson) {
        with(null);
        String v = bootstrapJson == null ? "{}" : bootstrapJson;
        commitChecked(sharedPreferences.edit().putString(KEY_AUTH_BOOTSTRAP, v),
                KEY_AUTH_BOOTSTRAP, v);
    }

    public static String getAuthCardMetaJson() {
        with(null);
        String s = sharedPreferences.getString(KEY_AUTH_CARD_META, "{}");
        return s == null || s.isEmpty() ? "{}" : s;
    }

    public static void saveAuthCardMeta(String cardJson) {
        with(null);
        String v = cardJson == null ? "{}" : cardJson;
        commitChecked(sharedPreferences.edit().putString(KEY_AUTH_CARD_META, v),
                KEY_AUTH_CARD_META, v);
    }

    /** 账号登录的账号信息（无则 "{}"）。 */
    public static String getAuthAccountJson() {
        with(null);
        String s = sharedPreferences.getString(KEY_AUTH_ACCOUNT_JSON, "{}");
        return s == null || s.isEmpty() ? "{}" : s;
    }

    /** 保存账号信息：<b>按白名单重建</b>，密码/token 之类字段永远进不了盘。 */
    public static void saveAuthAccount(String accountJson) {
        with(null);
        String v = sanitizeAccountJson(accountJson);
        commitChecked(sharedPreferences.edit().putString(KEY_AUTH_ACCOUNT_JSON, v),
                KEY_AUTH_ACCOUNT_JSON, v);
    }

    /** 只保留展示所需的账号字段；未知字段（含 password/token）一律丢弃。 */
    private static String sanitizeAccountJson(String accountJson) {
        JSONObject out = new JSONObject();
        if (accountJson == null || accountJson.isEmpty()) {
            return out.toString();
        }
        try {
            JSONObject src = new JSONObject(accountJson);
            String[] keys = {"wp_user_id", "username", "display_name",
                    "vip_level", "vip_name", "vip_exp_date"};
            for (int i = 0; i < keys.length; i++) {
                if (!src.has(keys[i])) continue;
                Object v = src.opt(keys[i]);
                if (v == null || v == JSONObject.NULL) continue;
                out.put(keys[i], v);
            }
        } catch (Throwable ignored) {
        }
        return out.toString();
    }

    /** 会话是否在离线缓存窗口内有效（Native / Bridge 门控用） */
    public static boolean isAuthSessionValid() {
        with(null);
        long lastOk = sharedPreferences.getLong(KEY_AUTH_LAST_OK, 0L);
        int cacheSec = sharedPreferences.getInt(KEY_AUTH_CACHE_SEC, OFFLINE_GRACE_DEFAULT_SEC);
        if (cacheSec <= 0) cacheSec = OFFLINE_GRACE_DEFAULT_SEC;
        // 防篡改：本地不可信缓存值，上限夹到服务端口径（2026-11-11 修）
        //   历史：这里与 saveAuthSession/saveNetworkBootstrap 三处都硬夹 600 s，
        //   而服务端 offline_cache_seconds 默认 86400 —— 结果断网 10 分钟后
        //   Java 侧 isFeaturesAllowed 判死，native 会话却还活着 ⇒
        //   走 H5/conch 补丁通道的游戏「一半功能突然不能用」，走 native hook 的没事。
        if (cacheSec > OFFLINE_GRACE_MAX_SEC) cacheSec = OFFLINE_GRACE_MAX_SEC;
        long now = System.currentTimeMillis();
        boolean within = lastOk > 0 && (now - lastOk) <= (cacheSec * 1000L);
        if (!within) return false;
        // off：联网 bootstrap + grant；card / account：都要求 token（离线宽限口径相同）
        String mode = getAuthMode();
        if (AUTH_MODE_OFF.equals(mode)) {
            String grant = sharedPreferences.getString(KEY_AUTH_GRANT, "");
            return grant != null && !grant.isEmpty();
        }
        String token = sharedPreferences.getString(KEY_AUTH_TOKEN, "");
        return token != null && !token.isEmpty();
    }

    /** 禁止态强制关功能偏好（不受「保存功能偏好」开关影响） */
    public static void forceFeatureBool(int featureNum, boolean enabled) {
        if (featureNum >= UI_FEAT_MIN) return;
        with(null).writeBoolean(featureNum, enabled);
    }

    /** 强制写 int（滑块/下拉复位） */
    public static void forceFeatureInt(int featureNum, int value) {
        if (featureNum >= UI_FEAT_MIN) return;
        with(null).writeInt(featureNum, value);
    }

    public static void forceFeatureString(int featureNum, String text) {
        if (featureNum >= UI_FEAT_MIN) return;
        with(null).writeString(featureNum, text == null ? "" : text);
    }

    /** 关闭卡密模式：记录最近一次成功的联网配置拉取 */
    public static void saveNetworkBootstrap(int cacheSec, String bootstrapJson, String grant) {
        with(null);
        int sec = cacheSec > 0 ? cacheSec : OFFLINE_GRACE_DEFAULT_SEC;
        if (sec > OFFLINE_GRACE_MAX_SEC) sec = OFFLINE_GRACE_MAX_SEC;
        long nowMs = System.currentTimeMillis();
        SharedPreferences.Editor ed = sharedPreferences.edit()
                .putBoolean(KEY_CARD_AUTH_REQUIRED, false)
                .putLong(KEY_AUTH_LAST_OK, nowMs)
                .putInt(KEY_AUTH_CACHE_SEC, sec)
                .putString(KEY_AUTH_BOOTSTRAP, bootstrapJson == null ? "{}" : bootstrapJson);
        if (grant != null && !grant.isEmpty()) {
            ed.putString(KEY_AUTH_GRANT, grant);
        } else {
            ed.remove(KEY_AUTH_GRANT);
        }
        commitChecked(ed, KEY_AUTH_LAST_OK, nowMs);
    }

    /** @deprecated 请传 grant；保留重载避免旧 JS 直接崩 */
    public static void saveNetworkBootstrap(int cacheSec, String bootstrapJson) {
        saveNetworkBootstrap(cacheSec, bootstrapJson, null);
    }

    /**
     * 运行时 game_id 只认 so 烘焙值（GameConfig.h ← Android.mk 的 STARRY_GAME_*）。
     * 此处不再提供「默认游戏名」占位，避免切游戏后仍用错 id。
     */
    public static String getAuthGameId() {
        with(null);
        String id = sharedPreferences.getString(KEY_AUTH_GAME_ID, "");
        return id == null ? "" : id;
    }

    public static void setAuthGameId(String gameId) {
        with(null);
        String v = gameId == null ? "" : gameId.trim();
        sharedPreferences.edit().putString(KEY_AUTH_GAME_ID, v).apply();
    }

    public static void saveAuthSession(String token, String cardKey, long lastOkAt, int cacheSec,
                                       String expireAt, String bootstrapJson, String grant) {
        with(null);
        int sec = cacheSec > 0 ? cacheSec : OFFLINE_GRACE_DEFAULT_SEC;
        if (sec > OFFLINE_GRACE_MAX_SEC) sec = OFFLINE_GRACE_MAX_SEC;
        SharedPreferences.Editor ed = sharedPreferences.edit()
                .putBoolean(KEY_CARD_AUTH_REQUIRED, true)
                .putString(KEY_AUTH_MODE, AUTH_MODE_CARD)
                .putString(KEY_AUTH_TOKEN, token == null ? "" : token)
                // 不再长期存明文卡密（防备份泄露）；仅会话期可选
                .putString(KEY_AUTH_CARD, "")
                .putLong(KEY_AUTH_LAST_OK, lastOkAt)
                .putInt(KEY_AUTH_CACHE_SEC, sec)
                .putString(KEY_AUTH_EXPIRE, expireAt == null ? "" : expireAt)
                .putString(KEY_AUTH_BOOTSTRAP, bootstrapJson == null ? "{}" : bootstrapJson);
        if (grant != null && !grant.isEmpty()) {
            ed.putString(KEY_AUTH_GRANT, grant);
        } else {
            ed.remove(KEY_AUTH_GRANT);
        }
        // 解绑仍需要卡密：若传入则短存（可后续改内存）
        if (cardKey != null && !cardKey.isEmpty()) {
            ed.putString(KEY_AUTH_CARD, cardKey);
        }
        // 会话键同步落盘 + 回读校验：云机上一次打开「存了但读不回」正是 apply() 未刷盘
        boolean ok = commitChecked(ed, KEY_AUTH_TOKEN, token == null ? "" : token);
        if (!ok) {
            Log.e(TAG, "saveAuthSession write-back failed; device=" + getDeviceIdSource());
        }
    }

    public static void saveAuthSession(String token, String cardKey, long lastOkAt, int cacheSec,
                                       String expireAt, String bootstrapJson) {
        saveAuthSession(token, cardKey, lastOkAt, cacheSec, expireAt, bootstrapJson, null);
    }

    /**
     * 账号登录会话落盘（auth_mode=account）。
     *
     * <p>与卡密会话同口径：token + 离线宽限 + 短票 grant；<b>不存密码</b>，账号信息只存白名单
     * 字段（见 {@link #saveAuthAccount(String)}）。account 模式没有卡密，顺带清掉卡密残留
     * （card_key / card_meta），避免切回卡密模式时 UI 显示上一位卡密的信息。
     */
    public static void saveAccountSession(String token, long lastOkAt, int cacheSec,
                                          String expireAt, String bootstrapJson, String grant,
                                          String accountJson) {
        with(null);
        int sec = cacheSec > 0 ? cacheSec : OFFLINE_GRACE_DEFAULT_SEC;
        if (sec > OFFLINE_GRACE_MAX_SEC) sec = OFFLINE_GRACE_MAX_SEC;
        SharedPreferences.Editor ed = sharedPreferences.edit()
                .putString(KEY_AUTH_MODE, AUTH_MODE_ACCOUNT)
                .putBoolean(KEY_CARD_AUTH_REQUIRED, true)
                .putString(KEY_AUTH_TOKEN, token == null ? "" : token)
                .putString(KEY_AUTH_CARD, "")
                .putString(KEY_AUTH_CARD_META, "{}")
                .putLong(KEY_AUTH_LAST_OK, lastOkAt)
                .putInt(KEY_AUTH_CACHE_SEC, sec)
                .putString(KEY_AUTH_EXPIRE, expireAt == null ? "" : expireAt)
                .putString(KEY_AUTH_BOOTSTRAP, bootstrapJson == null ? "{}" : bootstrapJson)
                .putString(KEY_AUTH_ACCOUNT_JSON, sanitizeAccountJson(accountJson));
        if (grant != null && !grant.isEmpty()) {
            ed.putString(KEY_AUTH_GRANT, grant);
        } else {
            ed.remove(KEY_AUTH_GRANT);
        }
        boolean ok = commitChecked(ed, KEY_AUTH_TOKEN, token == null ? "" : token);
        if (!ok) {
            Log.e(TAG, "saveAccountSession write-back failed; device=" + getDeviceIdSource());
        }
    }

    public static void clearAuthSession() {
        clearAuthSession("unspecified");
    }

    /**
     * 清档（带原因）：<b>先留档再清</b>。备份写 auth_backup_*，记录清档时间与触发原因，
     * 然后才逐条 remove 会话键。备份失败不阻断清档（清档本身是安全动作）。
     */
    public static void clearAuthSession(String reason) {
        with(null);
        try {
            backupAuthSession(reason);
        } catch (Throwable t) {
            Log.w(TAG, "backup before clear failed: " + t);
        }
        // 保留 card_auth_required / auth_mode：冷启动仍知是否显示账号 Tab、该显示哪套登录区
        commitChecked(sharedPreferences.edit()
                .remove(KEY_AUTH_TOKEN)
                .remove(KEY_AUTH_CARD)
                .remove(KEY_AUTH_LAST_OK)
                .remove(KEY_AUTH_EXPIRE)
                .remove(KEY_AUTH_BOOTSTRAP)
                .remove(KEY_AUTH_GRANT)
                .remove(KEY_AUTH_CARD_META)
                .remove(KEY_AUTH_ACCOUNT_JSON), KEY_AUTH_TOKEN, null);
    }

    /** 把当前会话快照写进 auth_backup_*（空值也写空串：键在即证明「当时看过」）。 */
    public static void backupAuthSession(String reason) {
        with(null);
        long at = System.currentTimeMillis();
        SharedPreferences.Editor ed = sharedPreferences.edit()
                .putString(KEY_AUTH_BACKUP_PREFIX + "token", readStr(KEY_AUTH_TOKEN))
                .putString(KEY_AUTH_BACKUP_PREFIX + "grant", readStr(KEY_AUTH_GRANT))
                .putString(KEY_AUTH_BACKUP_PREFIX + "card", readStr(KEY_AUTH_CARD))
                .putString(KEY_AUTH_BACKUP_PREFIX + "device_id", readStr(KEY_DEVICE_ID))
                .putString(KEY_AUTH_BACKUP_PREFIX + "device_source", getDeviceIdSource())
                .putString(KEY_AUTH_BACKUP_PREFIX + "expire_at", readStr(KEY_AUTH_EXPIRE))
                .putString(KEY_AUTH_BACKUP_PREFIX + "card_meta", readStr(KEY_AUTH_CARD_META))
                .putLong(KEY_AUTH_BACKUP_PREFIX + "last_ok_at",
                        sharedPreferences.getLong(KEY_AUTH_LAST_OK, 0L))
                .putString(KEY_AUTH_BACKUP_REASON, reason == null ? "" : reason)
                .putLong(KEY_AUTH_BACKUP_AT, at);
        commitChecked(ed, KEY_AUTH_BACKUP_AT, at);
    }

    /** 上次清档时间（0 = 从未清过）；排障用，不参与判定。 */
    public static long getAuthBackupAt() {
        with(null);
        return sharedPreferences.getLong(KEY_AUTH_BACKUP_AT, 0L);
    }

    /** 上次清档原因；排障用，不参与判定。 */
    public static String getAuthBackupReason() {
        with(null);
        return readStr(KEY_AUTH_BACKUP_REASON);
    }

    private static String readStr(String key) {
        String v = sharedPreferences.getString(key, "");
        return v == null ? "" : v;
    }

    public static String exportAuthJSON() {
        with(null);
        JSONObject obj = new JSONObject();
        try {
            obj.put("base_url", getAuthBaseUrl());
            obj.put("game_id", getAuthGameId());
            obj.put("device_id", getOrCreateDeviceId());
            obj.put("token", sharedPreferences.getString(KEY_AUTH_TOKEN, ""));
            obj.put("card_key", sharedPreferences.getString(KEY_AUTH_CARD, ""));
            obj.put("last_ok_at", sharedPreferences.getLong(KEY_AUTH_LAST_OK, 0L));
            obj.put("cache_sec", sharedPreferences.getInt(KEY_AUTH_CACHE_SEC, OFFLINE_GRACE_DEFAULT_SEC));
            obj.put("expire_at", sharedPreferences.getString(KEY_AUTH_EXPIRE, ""));
            obj.put("card_auth_enabled", isCardAuthRequired());
            obj.put("auth_mode", getAuthMode());
            obj.put("account", new JSONObject(getAuthAccountJson()));
            obj.put("menu_enabled", isMenuEnabled());
            obj.put("grant", sharedPreferences.getString(KEY_AUTH_GRANT, ""));
            String boot = sharedPreferences.getString(KEY_AUTH_BOOTSTRAP, "{}");
            obj.put("bootstrap", new JSONObject(boot == null || boot.isEmpty() ? "{}" : boot));
        } catch (Exception ignored) {}
        return obj.toString();
    }

    /** popup_mode=once_device：本机是否已读过该公告 id */
    public static boolean isAnnounceSeen(Object id) {
        String key = normalizeAnnounceId(id);
        if (key == null) return false;
        with(null);
        Set<String> set = sharedPreferences.getStringSet(KEY_ANN_SEEN, Collections.emptySet());
        return set != null && set.contains(key);
    }

    public static void markAnnounceSeen(Object id) {
        String key = normalizeAnnounceId(id);
        if (key == null) return;
        with(null);
        Set<String> old = sharedPreferences.getStringSet(KEY_ANN_SEEN, Collections.emptySet());
        Set<String> next = new HashSet<>(old != null ? old : Collections.emptySet());
        if (!next.add(key)) return;
        sharedPreferences.edit().putStringSet(KEY_ANN_SEEN, next).apply();
    }

    private static String normalizeAnnounceId(Object id) {
        if (id == null || id == JSONObject.NULL) return null;
        String key = String.valueOf(id).trim();
        if (key.isEmpty() || "null".equalsIgnoreCase(key)) return null;
        return key;
    }
}
