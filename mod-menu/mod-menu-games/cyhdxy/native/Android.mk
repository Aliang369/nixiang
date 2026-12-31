LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)
include $(CLEAR_VARS)
LOCAL_MODULE := cyhdxy_hook
LOCAL_SRC_FILES := CyhdxyMod.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Dobby
LOCAL_CPPFLAGS := -O2 -std=c++17 -fexceptions -fpermissive -fvisibility=hidden
ifdef STARRY_DIAG
LOCAL_CPPFLAGS += -DSTARRY_DIAG=1
endif
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all
LOCAL_LDLIBS := -llog -ldl
LOCAL_STATIC_LIBRARIES := Dobby
include $(BUILD_SHARED_LIBRARY)