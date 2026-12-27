LOCAL_PATH := $(call my-dir)

# 战魂铭人 3.9.0（zhmr）私有 hook 模块
# 0 Dobby hook / 0 runtime_invoke：纯运行时直写 + 安全读（见 ZhmrMod.cpp 头注）
include $(CLEAR_VARS)
LOCAL_MODULE := zhmr_hook
LOCAL_SRC_FILES := ZhmrMod.cpp \
                   Includes/Utils.cpp \
                   Unity/Il2CppApi.cpp \
                   xDL/xdl.c \
                   xDL/xdl_iterate.c \
                   xDL/xdl_linker.c \
                   xDL/xdl_util.c \
                   xDL/xdl_lzma.c
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/Includes $(LOCAL_PATH)/Unity $(LOCAL_PATH)/xDL
LOCAL_CFLAGS := -O2 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
LOCAL_CPPFLAGS := -O2 -std=c++17 -w -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
LOCAL_LDFLAGS := -Wl,--gc-sections,--strip-all,--exclude-libs,ALL
LOCAL_LDLIBS := -llog -landroid -ldl
include $(BUILD_SHARED_LIBRARY)
