LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := lfdl_hook
LOCAL_SRC_FILES := LfdlMod.cpp
LOCAL_CPPFLAGS := -O2 -std=c++17 -fexceptions -fvisibility=hidden
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all
LOCAL_LDLIBS := -llog
include $(BUILD_SHARED_LIBRARY)
