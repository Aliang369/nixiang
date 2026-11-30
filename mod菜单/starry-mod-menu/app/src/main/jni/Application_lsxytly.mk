APP_ABI := arm64-v8a
APP_PLATFORM := android-21
# ACE 包（libtprt/libt ersafe2）禁止在 lib/ 新增条目 ⇒ so 必须挤进已有槽位
# （等长替换某个游戏不加载的 so）；因此去掉 libc++_shared.so 依赖，静态链 STL。
# 复制自公共 Application.mk，只改本行（2026-11-29）
APP_STL := c++_static
APP_CPPFLAGS := -std=c++17 -fexceptions -fpermissive
