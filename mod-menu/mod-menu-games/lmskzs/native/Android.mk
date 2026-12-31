LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)

include $(CLEAR_VARS)
LOCAL_MODULE := lmskzs_hook
LOCAL_SRC_FILES := LmskzsBridge.cpp LvmengMod.cpp LvmengBattle.cpp LvmengSeccomp.cpp LvmengCage.cpp Unity/Il2CppApi.cpp xDL/xdl.c xDL/xdl_iterate.c xDL/xdl_linker.c xDL/xdl_util.c xDL/xdl_lzma.c
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Includes $(LOCAL_PATH)/Unity $(LOCAL_PATH)/Dobby $(LOCAL_PATH)/xDL
LOCAL_CFLAGS := -O2 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
LOCAL_CPPFLAGS := -O2 -std=c++17 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
ifdef STARRY_DIAG
LOCAL_CPPFLAGS += -DSTARRY_DIAG=1
endif
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all,--exclude-libs,ALL
LOCAL_LDLIBS := -llog -landroid -ldl
LOCAL_STATIC_LIBRARIES := Dobby
include $(BUILD_SHARED_LIBRARY)
