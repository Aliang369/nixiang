LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)
include $(CLEAR_VARS)
LOCAL_MODULE := yszx_hook
LOCAL_SRC_FILES := YszxMod.cpp YsxzExitTrace.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Dobby
LOCAL_CPPFLAGS := -O2 -std=c++17 -fexceptions -fpermissive -fvisibility=hidden
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all
LOCAL_LDLIBS := -llog
LOCAL_STATIC_LIBRARIES := Dobby
include $(BUILD_SHARED_LIBRARY)
include $(CLEAR_VARS)
LOCAL_MODULE := yszx_early
LOCAL_SRC_FILES := YsxzSecShell.cpp YszxEarly.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Includes
LOCAL_CPPFLAGS := -O2 -std=c++17 -fexceptions -fpermissive -fvisibility=hidden
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all
LOCAL_LDLIBS := -llog
include $(BUILD_SHARED_LIBRARY)
