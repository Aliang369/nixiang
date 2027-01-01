LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := blfx_hook
LOCAL_SRC_FILES := BlfxMod.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)
LOCAL_CPPFLAGS := -O2 -std=c++17 -fexceptions -fvisibility=hidden
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all
LOCAL_LDLIBS := -llog -ldl
include $(BUILD_SHARED_LIBRARY)
