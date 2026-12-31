LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)
include $(CLEAR_VARS)
LOCAL_MODULE := wlda_hook
LOCAL_SRC_FILES := WldaMod.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Dobby $(LOCAL_PATH)/Includes
LOCAL_CFLAGS := -O2 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
LOCAL_CPPFLAGS := -O2 -std=c++17 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all,--exclude-libs,ALL
LOCAL_LDLIBS := -llog -landroid -ldl
LOCAL_STATIC_LIBRARIES := Dobby
include $(BUILD_SHARED_LIBRARY)
