LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)
include $(CLEAR_VARS)
LOCAL_MODULE := dkzj_hook
LOCAL_SRC_FILES := DkzjMod.cpp \
                   DkzjEntry.cpp \
                   Includes/Utils.cpp \
                   Unity/Il2CppApi.cpp \
                   xDL/xdl.c \
                   xDL/xdl_iterate.c \
                   xDL/xdl_linker.c \
                   xDL/xdl_util.c \
                   xDL/xdl_lzma.c
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Dobby $(LOCAL_PATH)/Includes $(LOCAL_PATH)/Unity $(LOCAL_PATH)/xDL
LOCAL_CFLAGS := -O2 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
LOCAL_CPPFLAGS := -O2 -std=c++17 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls -DDKZJ_TARGET_1_7_0
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all,--exclude-libs,ALL
LOCAL_LDLIBS := -llog -landroid -ldl
LOCAL_STATIC_LIBRARIES := Dobby
include $(BUILD_SHARED_LIBRARY)
