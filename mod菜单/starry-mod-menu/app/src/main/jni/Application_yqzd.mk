# yqzd 私有：底包 lib/ 无 libc++_shared.so，且 ACE 禁止新增 lib 条目 ⇒ STL 静态链
APP_ABI := arm64-v8a
APP_PLATFORM := android-21
APP_STL := c++_static
APP_CPPFLAGS := -std=c++17 -fexceptions -fpermissive
