LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)
include $(CLEAR_VARS)
LOCAL_MODULE := ppkdc2_hook
LOCAL_SRC_FILES := Ppkdc2Mod.cpp Unity/Il2CppApi.cpp Includes/Utils.cpp Includes/hmac_sha256.c xDL/xdl.c xDL/xdl_iterate.c xDL/xdl_linker.c xDL/xdl_util.c xDL/xdl_lzma.c
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Includes $(LOCAL_PATH)/Unity $(LOCAL_PATH)/Dobby $(LOCAL_PATH)/KittyMemory $(LOCAL_PATH)/KittyMemory/Deps/Keystone/includes $(LOCAL_PATH)/xDL
LOCAL_CPPFLAGS := -w -s -Wno-error=format-security -fvisibility=hidden -std=c++17 -fpermissive -fexceptions -fno-emulated-tls
LOCAL_CFLAGS := -w -s -Wno-error=format-security -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all,--exclude-libs,ALL
LOCAL_LDLIBS := -llog -landroid -ldl
LOCAL_STATIC_LIBRARIES := Dobby
include $(BUILD_SHARED_LIBRARY)
