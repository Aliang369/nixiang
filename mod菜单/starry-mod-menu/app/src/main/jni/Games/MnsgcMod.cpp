/* ================================================================
 *  MnsgcMod — 模拟三国城（Godot 4.7）星光模块
 *
 *  本游戏是 Godot，玩法脚本 AOT 进引擎、无 IL2CPP 符号可挂，
 *  因此本模块**不做 native 挂点**：菜单只负责出 UI 与落状态，
 *  状态由框架写入 filesDir/starry_state.txt（StateMirror），
 *  引擎侧适配脚本读取该文件后调用 GameServer 的官方接口。
 *  ================================================================ */
#include "MnsgcMod.h"
#include <android/log.h>

#define LOG_TAG "StarryMnsgc"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

static bool g_ready = false;

bool Mnsgc_TryInit(JavaVM* vm) {
    (void)vm;
    g_ready = true;
    LOGI("mnsgc mod ready (godot side adapter)");
    return true;
}

bool Mnsgc_IsReady() {
    return g_ready;
}

void Mnsgc_OnFeatureChanged(int featNum, bool enabled) {
    LOGI("feature %d -> %d", featNum, enabled ? 1 : 0);
}

void Mnsgc_OnValueChanged(int featNum, int value) {
    LOGI("value %d -> %d", featNum, value);
}

void Mnsgc_Tick(const bool* features, const int* values) {
    (void)features; (void)values;
}

void Mnsgc_ForceClear() {
    LOGI("force clear");
}
