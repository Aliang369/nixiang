LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)
include $(CLEAR_VARS)
LOCAL_MODULE := mxyzt_hook
LOCAL_SRC_FILES := MxytzMod.cpp MxytzBattle.cpp MxyztUtil.cpp MxyztJni.cpp Unity/Il2CppApi.cpp \
                   xDL/xdl.c xDL/xdl_iterate.c xDL/xdl_linker.c xDL/xdl_util.c xDL/xdl_lzma.c
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Dobby $(LOCAL_PATH)/Includes $(LOCAL_PATH)/Unity
LOCAL_CPPFLAGS := -O2 -std=c++17 -fexceptions -fpermissive -fvisibility=hidden
LOCAL_CFLAGS := -O2 -fvisibility=hidden -fpermissive
ifeq ($(MXYZT_GUNNER_DIAG),1)
LOCAL_CPPFLAGS += -DMXYTZ_GUNNER_DIAG=1
LOCAL_CFLAGS += -DMXYTZ_GUNNER_DIAG=1
endif
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all
LOCAL_LDLIBS := -llog -ldl
LOCAL_STATIC_LIBRARIES := Dobby
include $(BUILD_SHARED_LIBRARY)