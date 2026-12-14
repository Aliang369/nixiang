APP_ABI := arm64-v8a
APP_PLATFORM := android-21
# 跑跑卡丁车 1.48.2 定制版（ppkdc1）：
# 签名块载荷形态下进程内没有 libc++_shared.so 提供者，必须静态链 STL
# （同 Application_ppkdc.mk / 原版硬约束 B4/D9）。
APP_STL := c++_static
APP_CPPFLAGS := -std=c++17 -fexceptions -fpermissive
