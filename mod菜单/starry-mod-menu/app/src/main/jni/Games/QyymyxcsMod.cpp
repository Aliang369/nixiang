/* ================================================================
 *  QyymyxcsMod — 契约与冒险：英雄传说（Godot fork AOT）星光模块
 *  功能全在引擎侧（starry_engine.gd autoload），本文件只提供菜单功能表。
 *
 *  2026-12-07：黑市/签到/BOSS 三项并入框架 StateMirror 主状态
 *  （starry_state.txt 0..9 共 10 位），不再写任何私有旁路文件。
 *  菜单开关由 ModBridge -> StateMirror 直接落文件，native 侧只留日志。
 *  ================================================================ */
#include "QyymyxcsMod.h"
#include <android/log.h>

#define LOG_TAG "StarryQyymyxcs"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

static bool g_ready = false;

bool Qyymyxcs_TryInit(JavaVM* vm) {
    (void)vm;
    g_ready = true;
    LOGI("qyymyxcs mod ready (menu state via StateMirror 0..9)");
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
    (void)features;
    (void)values;
}

void Qyymyxcs_ForceClear() {
    LOGI("force clear (menu state file is authoritative)");
}
