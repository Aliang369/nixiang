# ============================================================
#  Android_zspms_feat.mk — 战双帕弥什「功能 so」独立构建（热装载用）
#
#  只产出一个 so：libzspms_feat.so，由 agent 的命令通道 load 到运行中的进程，
#  不进 APK、不碰 Android.mk / Android_zspms.mk（底座仍按原样出包）。
#
#  自包含：Unity/Il2CppApi.cpp（自解析 il2cpp_*）+ xDL + libdobby.a 全静态链进来，
#  不依赖 libstarry_magic.so 的任何导出符号。
#
#  构建（脚本已封装：04_scripts/战双帕弥什/zspms_feat_build.sh）：
#    cd app/src/main/jni && ndk-build NDK_PROJECT_PATH=../.. \
#      APP_BUILD_SCRIPT=./Android_zspms_feat.mk \
#      NDK_APPLICATION_MK=./Application_zspms_feat.mk \
#      NDK_OUT=../../obj_zspms_feat NDK_LIBS_OUT=../../libs_zspms_feat -j8
# ============================================================
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := Dobby
LOCAL_SRC_FILES := Dobby/$(TARGET_ARCH_ABI)/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)

include $(CLEAR_VARS)

LOCAL_MODULE    := zspms_feat

# -fno-emulated-tls：Android clang 默认 emutls 会引 __emutls_get_address，
#   宿主若没这份符号就 dlopen 失败（本 so 走 dlopen 装载，必须带）。
# --exclude-libs,ALL：静态库（Dobby/xDL）符号不进动态符号表，
#   免得和底座里那份同名实现互相干扰。
LOCAL_CFLAGS    := -w -s -Wno-error=format-security -fvisibility=hidden -fpermissive -fexceptions -fno-emulated-tls
FV ?= FV1
LOCAL_CPPFLAGS  := -w -s -Wno-error=format-security -fvisibility=hidden -std=c++17 -fpermissive -fexceptions -fno-emulated-tls -DZSPMS_FV="\"$(FV)\""
LOCAL_LDFLAGS   := -Wl,--gc-sections,--strip-all,--exclude-libs,ALL
LOCAL_LDLIBS    := -llog -landroid -ldl

LOCAL_ARM_MODE  := arm

LOCAL_SRC_FILES := Games/zspms_feat.cpp \
                   Unity/Il2CppApi.cpp \
                   Includes/Utils.cpp \
                   Includes/hmac_sha256.c \
                   xDL/xdl.c \
                   xDL/xdl_iterate.c \
                   xDL/xdl_linker.c \
                   xDL/xdl_util.c \
                   xDL/xdl_lzma.c

LOCAL_C_INCLUDES := $(LOCAL_PATH) \
                    $(LOCAL_PATH)/Includes \
                    $(LOCAL_PATH)/Unity \
                    $(LOCAL_PATH)/Games \
                    $(LOCAL_PATH)/Dobby \
                    $(LOCAL_PATH)/KittyMemory \
                    $(LOCAL_PATH)/KittyMemory/Deps/Keystone/includes \
                    $(LOCAL_PATH)/xDL

LOCAL_STATIC_LIBRARIES := Dobby

include $(BUILD_SHARED_LIBRARY)
