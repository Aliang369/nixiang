# 战双帕弥什「功能 so」构建参数（与底座 Application.mk 分开，避免互相影响）
#   c++_static：热装载的 so 自包含，宿主（游戏进程）已有一份 libc++_shared 也不受影响
#   APP_ABI：雷电进程跑的是 arm64（houdini 转译），code_cache 里的底座 so 也是 aarch64
APP_ABI := arm64-v8a
APP_PLATFORM := android-21
APP_STL := c++_static
APP_CPPFLAGS := -std=c++17 -fexceptions -fpermissive
