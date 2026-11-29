// ============================================================================
//  MfqlMod.cpp — 魔法奇录 星光菜单游戏模块（Cocos Creator 2.x）
//
//  设计：**只在 JS 引擎执行入口做内存补丁**（2026-11-29 改）。
//    免广告的 JS 逻辑（SdkManger.showAd 短路 / BuiltInAd.showAd 短路 / 平台层 _playAD
//    兜底）不写文件、不改热更资源：hook se::ScriptEngine::evalString，在脚本真正执行前
//    把这段 JS 换成补丁版。热更目录的 index.js 由服务器下发、设备无 root 写不进去，
//    但无论哪一份 JS 被加载都会经过这里 ⇒ 包内版 / 热更版 / 以后换代全部覆盖。
//    开关判据仍是 Java 侧 MfqlHooks（后台允许 → bootstrap 单项门控 → 本地开关）；
//    关闭开关时不改写任何脚本，行为与官方一致。
// ============================================================================

#include "MfqlMod.h"
#include "MfqlJsPatch.h"

#include <atomic>
#include <cstring>
#include <string>

#include <dlfcn.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"

#define MFQL_TAG "[Mfql]"

static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_freeAd{false};
static std::atomic<int> g_evalHookState{0};
static std::atomic<int> g_patchCount{0};
static std::atomic<int> g_missCount{0};

// se::ScriptEngine::evalString(const char*, long, Value*, const char*) —— 成员函数，
// 第一个参数是 this。热更 bundle 走 window.require(path) → runScript(path) → 这里。
typedef void (*MfqlEvalStringFn)(void* self, const char* script, long len, void* ret,
                                 const char* fileName);
static MfqlEvalStringFn g_origEvalString = nullptr;

static size_t MfqlCountOf(const std::string& hay, const char* needle) {
    size_t nl = strlen(needle);
    if (nl == 0) return 0;
    size_t n = 0, pos = 0;
    while ((pos = hay.find(needle, pos)) != std::string::npos) {
        ++n;
        pos += nl;
    }
    return n;
}

// false = 不是目标脚本 / 锚点不唯一 / 已打过补丁（宁可不动，也不半补）
static bool MfqlBuildPatched(const char* script, long len, std::string& out) {
    if (script == nullptr || len <= 0) return false;
    std::string src(script, (size_t) len);
    if (src.find("starry_mfql_freead_v1") != std::string::npos) return false;
    for (int i = 0; i < kMfqlJsPatchCount; ++i) {
        const MfqlJsPatch& p = kMfqlJsPatches[i];
        size_t c = MfqlCountOf(src, p.anchor);
        if (c == 0 && p.optional) continue;
        if (c != 1) return false;
    }
    for (int i = 0; i < kMfqlJsPatchCount; ++i) {
        const MfqlJsPatch& p = kMfqlJsPatches[i];
        size_t pos = src.find(p.anchor);
        if (pos == std::string::npos) continue;  // optional 缺省
        src.insert(pos + strlen(p.anchor), p.insert);
    }
    out.assign(kMfqlJsPrefix);
    out += src;
    return true;
}

static void MfqlEvalStringHook(void* self, const char* script, long len, void* ret,
                               const char* fileName) {
    if (g_origEvalString == nullptr) return;
    // 只处理"整份游戏 bundle"级别的大脚本；小脚本原样放行，避免影响引擎初始化
    if (len > 2000000 && script != nullptr) {
        std::string patched;
        if (MfqlBuildPatched(script, len, patched)) {
            int n = ++g_patchCount;
            LOGI("%s eval patch #%d: %ld -> %d bytes", MFQL_TAG, n, len, (int) patched.size());
            g_origEvalString(self, patched.c_str(), (long) patched.size(), ret, fileName);
            return;
        }
        if (++g_missCount <= 3) {
            LOGI("%s eval miss: len=%ld（锚点不唯一或已补丁）", MFQL_TAG, len);
        }
    }
    g_origEvalString(self, script, len, ret, fileName);
}

static void MfqlInstallEvalHook() {
    if (g_evalHookState.exchange(1) != 0) return;
    static const char* kSym = "_ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_";
    void* sym = nullptr;
    void* handle = dlopen("libcocos2djs.so", RTLD_NOW | RTLD_NOLOAD);
    if (handle != nullptr) sym = dlsym(handle, kSym);
    if (sym == nullptr) sym = dlsym(RTLD_DEFAULT, kSym);
    if (sym == nullptr) {
        LOGI("%s eval hook: symbol not found", MFQL_TAG);
        return;
    }
    int rc = DobbyHook(sym, (void*) &MfqlEvalStringHook, (void**) &g_origEvalString);
    LOGI("%s eval hook rc=%d sym=%p", MFQL_TAG, rc, sym);
}

bool Mfql_TryInit(JavaVM* vm) {
    (void)vm;
    if (g_ready.exchange(true)) return true;
    MfqlInstallEvalHook();
    LOGI("%s init ok (evalString 内存补丁已挂钩)", MFQL_TAG);
    return true;
}

bool Mfql_IsReady() { return g_ready.load(); }

void Mfql_OnFeatureChanged(int featNum, bool enabled) {
    if (featNum == MFQL_FEAT_FREE_AD) {
        g_freeAd.store(enabled);
        LOGI("%s feature #%d=free_ad %s", MFQL_TAG, featNum, enabled ? "ON" : "OFF");
    }
}

void Mfql_OnValueChanged(int featNum, int value) {
    (void)featNum;
    (void)value;
}

void Mfql_Tick(const bool* features, const int* values) {
    // 0 hook 模块：Tick 只做状态镜像，不触碰游戏内存。
    (void)values;
    if (!features) return;
    g_freeAd.store(features[MFQL_FEAT_FREE_AD]);
}

void Mfql_ForceClear() {
    g_freeAd.store(false);
    LOGI("%s force clear", MFQL_TAG);
}
