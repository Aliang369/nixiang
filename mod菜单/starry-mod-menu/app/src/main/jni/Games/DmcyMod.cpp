/* ================================================================
 *  DmcyMod.cpp — 盗墓长生印 3.3.8（Cocos2d-x / TapTap）菜单实现
 *
 *  抓点来源（原版与斌哥改包 libcocos2dcpp.so 逐字节相同，偏移可直接用）：
 *    读档拦截  cocos2d::UserDefault::getIntegerForKey(const char*, int)   0x1355da4
 *    实例捕获  HelloWorld::init()                                         0xb28ae0
 *    每帧驱动  cocos2d::Director::drawScene()                             0x1318c24
 *    加道具    WuPin::SetWuPins(int idx, float count)                     0xc31f98
 *  对象布局：g_hw+0x9b0 槽数(452) / g_hw+0x9b8+i*0x130 影子数量(float)
 *            *(g_hw+0x328) = WuPin*，wp+0x2ab84 槽数(452)，wp+0xb38+i*0x130 实际数量(float)
 *            g_hw+0x5228 钱(float)
 *
 *  安全底线：orig 必调 / drawScene 防重入 / 指针与槽数双重校验 / 批量分帧 / 开关全关零副作用
 * ================================================================ */
#include "DmcyMod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <sys/uio.h>
#include <unistd.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"

#define TARGET_LIB "libcocos2dcpp.so"

// ---- 符号名（本版实测，跨版本以 dlsym 结果为准，解析不到即整体不装）----
static const char* kSymGetInt    = "_ZN7cocos2d11UserDefault16getIntegerForKeyEPKci";
static const char* kSymHwInit    = "_ZN10HelloWorld4initEv";
static const char* kSymDrawScene = "_ZN7cocos2d8Director9drawSceneEv";
static const char* kSymSetWuPins = "_ZN5WuPin9SetWuPinsEif";
static const char* kSymWuPinVt   = "_ZTV5WuPin";

// ---- 对象偏移（3.3.8 实测；槽数不匹配即拒绝动作，绝不盲写）----
static const int   kSlots       = 452;      // 0x1c4
static const int   kStride      = 0x130;    // 304
static const size_t kOffHwCnt   = 0x9b0;
static const size_t kOffHwItems = 0x9b8;
static const size_t kOffHwWuPin = 0x328;
static const size_t kOffHwMoney = 0x5228;
static const size_t kOffWpCnt   = 0x2ab84;
static const size_t kOffWpItems = 0xb38;

// ---- 数值上限（与斌哥包一致）----
static const int   kMaxInt   = 999999999;
static const float kMaxMoney = 999000000.0f;

typedef int  (*getInt_t)(void*, const char*, int);
typedef bool (*hwInit_t)(void*);
typedef void (*drawScene_t)(void*);
typedef void (*setWuPins_t)(void*, int, float);

static getInt_t     origGetInt    = nullptr;
static hwInit_t     origHwInit    = nullptr;
static drawScene_t  origDrawScene = nullptr;
static setWuPins_t  pSetWuPins    = nullptr;
static setWuPins_t  origSetWuPins = nullptr;

static std::atomic<void*> g_hw{nullptr};
static std::atomic<int>   g_money{0};
static std::atomic<int>   g_zuan{0};
static std::atomic<int>   g_qty{999};
static std::atomic<int>   g_batchCursor{-1};   // -1 空闲；否则为下一个要写的槽位
static std::atomic<int>   g_batchEnd{0};      // 本次批量写到哪（不含）
static std::atomic<int>   g_batchQty{0};
static std::atomic<int>   g_batchWait{0};

// GM 面板命令队列（Java 写文件 → 这里读；避免新增 JNI 导出）
static const char* kCmdPath = "/data/data/com.beipai.csj.daomu/files/dmcy_cmd.txt";
static const char* kGmPath  = "/data/data/com.beipai.csj.daomu/files/dmcy_gm.txt";
static const int   kPendMax = 16;
static int  g_pendIdx[kPendMax];
static int  g_pendQty[kPendMax];
static std::atomic<int> g_pendCount{0};

static void Enqueue(int idx, int qty) {
    int n = g_pendCount.load();
    if (n >= kPendMax) return;
    g_pendIdx[n] = idx;
    g_pendQty[n] = qty;
    g_pendCount.store(n + 1);
}

static void PollCmdFile() {
    if (g_batchCursor.load() >= 0) return;          // 有任务在跑，先不读
    FILE* f = fopen(kCmdPath, "r");
    if (!f) return;
    char buf[128];
    int lines = 0;
    while (lines < kPendMax && fgets(buf, sizeof(buf), f)) {
        int idx = -1, qty = 0;
        if (sscanf(buf, "%d %d", &idx, &qty) == 2 && idx >= 0 && idx < kSlots && qty > 0) {
            if (qty > 999999) qty = 999999;
            Enqueue(idx, qty);
        }
        lines++;
    }
    fclose(f);
    remove(kCmdPath);                                // 取走即清，避免重复执行
    if (g_pendCount.load() > 0) LOGI("[DM] cmd loaded n=%d", g_pendCount.load());
}
static std::atomic<int>   g_installed{0};
static thread_local int   t_inDraw = 0;

// ---------------------------------------------------------------- 校验助手
static inline bool HwOk(void* hw) {
    if (!hw) return false;
    return *(int*)((char*)hw + kOffHwCnt) == kSlots;
}

// 安全读：运行期 dlsym 取 process_vm_readv 读自身内存（NDK 桩库不导出，不能直接链）
// 坏地址返回 false 而不是 SIGSEGV；取不到该符号时退回普通读（调用方只用于扫描，仍会二次校验）
typedef ssize_t (*pvr_t)(pid_t, const struct iovec*, unsigned long, const struct iovec*, unsigned long, unsigned long);

static pvr_t GetPvr() {
    static pvr_t fn = (pvr_t)dlsym(RTLD_DEFAULT, "process_vm_readv");
    return fn;
}

static bool SafeRead(const void* addr, void* out, size_t n) {
    pvr_t fn = GetPvr();
    if (!fn) return false;
    struct iovec local{ out, n };
    struct iovec remote{ const_cast<void*>(addr), n };
    return fn(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)n;
}

static inline bool WpOk(const void* wp) {
    if (!wp) return false;
    int v = 0;
    return SafeRead((const char*)wp + kOffWpCnt, &v, 4) && v == kSlots;
}

static void* g_vtWuPin = nullptr;            // _ZTV5WuPin；对象首字 == 它 + 0x10
static std::atomic<void*> g_wpFromSet{nullptr};  // 游戏调用 SetWuPins 时抓到的 this
static void* g_wuPin = nullptr;

static inline bool VtOk(const void* wp) {
    if (!wp || !g_vtWuPin) return false;
    void* vt = nullptr;
    if (!SafeRead(wp, &vt, 8)) return false;
    return vt == (void*)((char*)g_vtWuPin + 0x10);
}

// 找物品对象：SetWuPins 抓到的实例 → 0x328 → 全偏移扫描（判据：vtable 命中 或 +0x2ab84==452）
static void* FindWuPin(void* hw) {
    void* fromSet = g_wpFromSet.load(std::memory_order_relaxed);
    if (VtOk(fromSet)) return fromSet;
    if (VtOk(g_wuPin)) return g_wuPin;
    if (WpOk(g_wuPin)) return g_wuPin;
    void* direct = nullptr;
    if (SafeRead((char*)hw + kOffHwWuPin, &direct, 8) && WpOk(direct)) {
        g_wuPin = direct;
        LOGI("[DM] wuPin via +0x%x = %p", (unsigned)kOffHwWuPin, direct);
        return g_wuPin;
    }
    for (size_t off = 0x300; off <= 0x900; off += 8) {
        void* cand = nullptr;
        if (!SafeRead((char*)hw + off, &cand, 8) || !cand) continue;
        if (WpOk(cand)) {
            g_wuPin = cand;
            LOGI("[DM] wuPin found by scan +0x%zx = %p", off, cand);
            return g_wuPin;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------- hooks
static int Hooked_GetInt(void* self, const char* key, int def) {
    if (key) {
        if (g_money.load(std::memory_order_relaxed) && std::strcmp(key, "Qian") == 0)     return kMaxInt;
        if (g_zuan.load(std::memory_order_relaxed)  && std::strcmp(key, "Zuan_Num") == 0) return kMaxInt;
    }
    return origGetInt ? origGetInt(self, key, def) : def;
}

static bool Hooked_HwInit(void* self) {
    bool ok = origHwInit ? origHwInit(self) : false;
    if (ok && self) {
        g_hw.store(self);
        LOGI("[DM] HelloWorld=%p slots=%d", self, *(int*)((char*)self + kOffHwCnt));
    }
    return ok;
}

static void DoMoneyLock(void* hw) {
    if (!g_money.load(std::memory_order_relaxed)) return;
    if (!HwOk(hw)) return;
    float* p = (float*)((char*)hw + kOffHwMoney);
    if (*p < kMaxMoney) *p = kMaxMoney;
}

static void DoItemBatch(void* hw) {
    int cur = g_batchCursor.load(std::memory_order_relaxed);
    if (cur < 0) return;

    void* wp = FindWuPin(hw);
    if (!wp || !pSetWuPins) {
        // 物品对象尚未创建（如未进存档/未开背包）：挂起等待，最多 15 秒再放弃
        int wait = g_batchWait.load() + 1;
        g_batchWait.store(wait);
        if (wait == 1) LOGI("[DM] waiting for wuPin (hw=%p)", hw);
        if (wait > 900) {
            LOGE("[DM] batch give up: wuPin=%p fn=%p hwSlots=%d", wp, pSetWuPins,
                 hw ? *(int*)((char*)hw + kOffHwCnt) : -1);
            g_batchCursor.store(-1);
            g_batchWait.store(0);
        }
        return;
    }

    float q = (float)g_batchQty.load(std::memory_order_relaxed);
    int limit = g_batchEnd.load();
    int end = cur + 16;                      // 每帧 16 项，避免单帧卡顿
    if (end > limit) end = limit;
    for (int i = cur; i < end; ++i) pSetWuPins(wp, i, q);
    if (end >= limit) {
        g_batchCursor.store(-1);
        g_batchWait.store(0);
        LOGI("[DM] batch done end=%d qty=%.0f", limit, q);
    } else {
        g_batchCursor.store(end);
    }
}

// 透传钩子：游戏自己调 SetWuPins 时把 this 抓下来（类型由 dlsym 的 vtable 兜底校验）
static void Hooked_SetWuPins(void* self, int idx, float cnt) {
    if (self && !g_wpFromSet.load(std::memory_order_relaxed)) {
        g_wpFromSet.store(self);
        void* vt = nullptr;
        SafeRead(self, &vt, 8);
        LOGI("[DM] SetWuPins first call self=%p idx=%d cnt=%.0f vt=%p expect=%p",
             self, idx, cnt, vt, g_vtWuPin ? (void*)((char*)g_vtWuPin + 0x10) : nullptr);
    }
    if (origSetWuPins) origSetWuPins(self, idx, cnt);
}

static void Hooked_DrawScene(void* self) {
    if (t_inDraw) { if (origDrawScene) origDrawScene(self); return; }
    t_inDraw = 1;
    void* hw = g_hw.load(std::memory_order_relaxed);
    if (hw) {
        DoMoneyLock(hw);
        DoItemBatch(hw);
    }
    t_inDraw = 0;
    if (origDrawScene) origDrawScene(self);
}

// ---------------------------------------------------------------- 安装
static bool InstallAll() {
    if (g_installed.load()) return true;

    void* h = dlopen(TARGET_LIB, RTLD_NOW);
    if (!h) { LOGE("[DM] dlopen %s failed: %s", TARGET_LIB, dlerror()); return false; }

    void* fGetInt = dlsym(h, kSymGetInt);
    void* fHwInit = dlsym(h, kSymHwInit);
    void* fDraw    = dlsym(h, kSymDrawScene);
    void* fSetItem = dlsym(h, kSymSetWuPins);
    if (!fGetInt || !fHwInit || !fDraw || !fSetItem) {
        LOGE("[DM] dlsym missing: getInt=%p hwInit=%p draw=%p setItems=%p",
             fGetInt, fHwInit, fDraw, fSetItem);
        return false;
    }
    pSetWuPins = (setWuPins_t)fSetItem;
    g_vtWuPin = dlsym(h, kSymWuPinVt);

    if (g_vtWuPin && DobbyHook(fSetItem, (void*)Hooked_SetWuPins, (void**)&origSetWuPins) != 0) {
        LOGE("[DM] hook SetWuPins failed (passthrough disabled)");
        origSetWuPins = nullptr;
    }

    if (DobbyHook(fGetInt, (void*)Hooked_GetInt, (void**)&origGetInt) != 0 || !origGetInt) {
        LOGE("[DM] hook getIntegerForKey failed"); return false;
    }
    if (DobbyHook(fHwInit, (void*)Hooked_HwInit, (void**)&origHwInit) != 0 || !origHwInit) {
        LOGE("[DM] hook HelloWorld::init failed"); return false;
    }
    if (DobbyHook(fDraw, (void*)Hooked_DrawScene, (void**)&origDrawScene) != 0 || !origDrawScene) {
        LOGE("[DM] hook drawScene failed"); return false;
    }

    g_installed.store(1);
    LOGI("[DM] hooks installed (getInt/hwInit/drawScene) setWuPins=%p", pSetWuPins);
    return true;
}

// ---------------------------------------------------------------- 对外接口
bool Dmcy_TryInit(JavaVM* /*vm*/) {
    return InstallAll();
}

bool Dmcy_IsReady() {
    return g_installed.load() != 0 && g_hw.load() != nullptr;
}

void Dmcy_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case DMCY_FEAT_MONEY:
            g_money.store(enabled ? 1 : 0);
            LOGI("[DM] money=%d", enabled);
            break;
        case DMCY_FEAT_ZUAN:
            g_zuan.store(enabled ? 1 : 0);
            LOGI("[DM] zuan=%d", enabled);
            break;
        case DMCY_FEAT_GM: {
            // GM 面板显隐由 Java 侧读这个文件决定（跨语言通道，避免新增 JNI 导出）
            FILE* f = fopen(kGmPath, "w");
            if (f) {
                fputs(enabled ? "1" : "0", f);
                fclose(f);
                LOGI("[DM] gm=%d", enabled);
            } else {
                LOGE("[DM] gm state write failed");
            }
            break;
        }
        default:
            break;
    }
}

void Dmcy_OnValueChanged(int /*featNum*/, int /*value*/) {
    // 菜单已无滑块项；数量由 GM 面板自己输入
}

void Dmcy_Tick(const bool* /*features*/, const int* /*values*/) {
    if (!g_installed.load()) InstallAll();      // 懒装：库晚到也能补上
    void* hw = g_hw.load(std::memory_order_relaxed);
    if (hw && !HwOk(hw)) g_hw.store(nullptr);   // 场景重建 → 旧指针作废

    // GM 命令通道：空闲时读一次文件，取一条起单件任务
    if (hw) {
        PollCmdFile();
        if (g_batchCursor.load() < 0 && g_pendCount.load() > 0) {
            int n = g_pendCount.load();
            int idx = g_pendIdx[0], qty = g_pendQty[0];
            for (int i = 1; i < n; i++) { g_pendIdx[i - 1] = g_pendIdx[i]; g_pendQty[i - 1] = g_pendQty[i]; }
            g_pendCount.store(n - 1);
            g_batchQty.store(qty);
            g_batchEnd.store(idx + 1);
            g_batchWait.store(0);
            g_batchCursor.store(idx);
            LOGI("[DM] gm add idx=%d qty=%d", idx, qty);
        }
    }

}

void Dmcy_ForceClear() {
    g_money.store(0);
    g_zuan.store(0);
    g_batchCursor.store(-1);
    LOGI("[DM] forceClear");
}
