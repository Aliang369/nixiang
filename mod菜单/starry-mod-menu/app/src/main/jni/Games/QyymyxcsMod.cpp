/* ================================================================
 *  QyymyxcsMod — 契约与冒险：英雄传说（Godot fork AOT）星光模块
 *  功能全在引擎侧（starry_engine.gd autoload），本文件只做状态镜像。
 *  ================================================================ */
#include "QyymyxcsMod.h"
#include <android/log.h>

#define LOG_TAG "StarryQyymyxcs"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

static bool g_ready = false;

bool Qyymyxcs_TryInit(JavaVM* vm) {
    (void)vm;
    g_ready = true;
    LOGI("qyymyxcs mod ready (godot side adapter)");
    return true;
}

bool Qyymyxcs_IsReady() {
    return g_ready;
}

void Qyymyxcs_OnFeatureChanged(int featNum, bool enabled) {
    LOGI("feature %d -> %d", featNum, enabled ? 1 : 0);
}

void Qyymyxcs_OnValueChanged(int featNum, int value) {
    LOGI("value %d -> %d", featNum, value);
}

void Qyymyxcs_Tick(const bool* features, const int* values) {
    (void)features; (void)values;
}

void Qyymyxcs_ForceClear() {
    LOGI("force clear");
}
