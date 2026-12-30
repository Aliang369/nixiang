#pragma once

#include <android/log.h>

#define LOGI(tag, ...) __android_log_print(ANDROID_LOG_INFO, "mhdldj", tag, ##__VA_ARGS__)
#define LOGW(tag, ...) __android_log_print(ANDROID_LOG_WARN, "mhdldj", tag, ##__VA_ARGS__)
#define LOGE(tag, ...) __android_log_print(ANDROID_LOG_ERROR, "mhdldj", tag, ##__VA_ARGS__)
