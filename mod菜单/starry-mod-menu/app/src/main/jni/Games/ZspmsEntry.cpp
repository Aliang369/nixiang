/* ================================================================
 *  ZspmsEntry — 战双帕弥什注册表入口（净底座，第六轮）
 *
 *  底座职责（只这三件）：
 *    1) agent 常驻（libzspms_agent.s0：il2cpp 解析 + 文件命令通道）
 *    2) 菜单壳（featureList / 授权 / tick 调度，全部由 MainModern.cpp 提供）
 *    3) 开关镜像：把菜单开关落到 files/zspms/{imm_on,kill_on,energy_on}，
 *       供热更「功能 so」（zspms_feat_vN.so）每 200ms 读取
 *
 *  ★底座不再装任何 il2cpp 钩子（第六轮口径）
 *    历史上的四钩（ProcessDamage/OnLifeChange/TryDie/ResultSerialize）已整体搬进
 *    Games/zspms_feat.cpp，改为热装载 so 承载 —— 改功能不再重打 2.1 GB 包。
 *    本文件因此不做任何 Il2Cpp 调用、不含 DobbyHook、不解析类与方法。
 *
 *  铁律：改菜单/回调只改本文件；MainModern.cpp / Main.cpp / GameConfig.h / 公共
 *        Android.mk 永不需要动；不用的回调留 nullptr，不要造假实现。
 * ================================================================
 */
#include "ModEntry.h"

#include <android/log.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>

#define TAG "ZSPMS"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

static const char* kZspms_Features[] = {
    "Category_战斗",        // 0
    "Toggle_无敌",          // 1  imm_on
    "Toggle_秒杀",          // 2  kill_on
    "Toggle_无限能量",      // 3  energy_on
};

namespace {

/* ---------------- 开关镜像（唯一职责：写文件） ----------------
 * 功能 so 的读取侧固定在 <外部 files>/zspms/*.on：
 *   imm_on / kill_on / energy_on = "1" 开、"0" 关
 * 只在状态变化时写，避免 200ms tick 反复落盘。 */
int g_last[4] = {-1, -1, -1, -1};   // 下标 = featNum；-1 = 未写过

const char* SwitchFile(int featNum) {
    switch (featNum) {
        case 1: return "imm_on";
        case 2: return "kill_on";
        case 3: return "energy_on";
        default: return nullptr;
    }
}

const char* SwDir() {
    static char dir[288];
    if (dir[0] != '\0') return dir;
    std::string pkg = "com.kurogame.haru.hero";
    FILE* f = fopen("/proc/self/cmdline", "rb");
    if (f) {
        char b[256];
        memset(b, 0, sizeof(b));
        const size_t n = fread(b, 1, sizeof(b) - 1, f);
        fclose(f);
        if (n > 0) {
            std::string s(b);
            const size_t colon = s.find(':');
            if (colon != std::string::npos) s = s.substr(0, colon);
            if (!s.empty() && s[0] == 'c') pkg = s;
        }
    }
    snprintf(dir, sizeof(dir), "/storage/emulated/0/Android/data/%s/files/zspms", pkg.c_str());
    return dir;
}

void WriteSwitch(int featNum, bool on) {
    const char* name = SwitchFile(featNum);
    if (!name) return;
    if (g_last[featNum] == (on ? 1 : 0)) return;
    const std::string dir = SwDir();
    mkdir(dir.c_str(), 0777);   // 已存在时返回 -1，忽略
    char path[384];
    snprintf(path, sizeof(path), "%s/%s", dir.c_str(), name);
    FILE* f = fopen(path, "w");
    if (!f) return;
    fputs(on ? "1" : "0", f);
    fclose(f);
    g_last[featNum] = on ? 1 : 0;
    LOGI("开关镜像 %s=%d", name, on ? 1 : 0);
}

bool Zspms_IsReady() { return true; }   // 底座无待初始化项

void Zspms_Tick(const bool* features, const int* /*values*/) {
    if (!features) return;
    for (int i = 1; i <= 3; ++i) WriteSwitch(i, features[i]);
}

void Zspms_OnFeatureChanged(int featNum, bool enabled) { WriteSwitch(featNum, enabled); }

void Zspms_ForceClear() {
    for (int i = 1; i <= 3; ++i) WriteSwitch(i, false);
}

}  // namespace

extern "C" const StarryGameMod* const GameMod_Get() {
    static const StarryGameMod mod = {
        .tag = "zspms",
        .authGameId = "zspms",
        .featureList = kZspms_Features,
        .featureCount = (int)(sizeof(kZspms_Features) / sizeof(kZspms_Features[0])),

        .waitLib = "libil2cpp.so",
        .initDelayMs = 0,            // 微秒；底座不碰 il2cpp，无需避开半初始化窗口
        .initRetryMax = 0,           // 0 = 不做启动期初始化（懒加载/无初始化）
        .initRetryIntervalMs = 2000000,
        .tickIntervalMs = 200000,    // 200ms

        .onLoad = nullptr,
        .tryInit = nullptr,          // 净底座：无钩子可装
        .isReady = Zspms_IsReady,
        .tick = Zspms_Tick,
        .onFeatureChanged = Zspms_OnFeatureChanged,
        .onValueChanged = nullptr,
        .onInputChanged = nullptr,
        .forceClear = Zspms_ForceClear,
        .onApplyPlayPatch = nullptr,
    };
    return &mod;
}
