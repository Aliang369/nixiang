APP_ABI := arm64-v8a
APP_PLATFORM := android-21
# 跑跑卡丁车（ACE + 签名块载具）：
#   载荷从 APK Signing Block 解到 code_cache 后用 System.load 绝对路径加载，
#   进程里**没有** libc++_shared.so（原包 lib/ 无此条目、也不能新增），
#   若 so 仍 NEEDED libc++_shared.so，dlopen 会因找不到依赖直接失败
#   （实测：MenuService 已起、so 未进 maps、ModBridge native 全部 UnsatisfiedLinkError）。
#   ⇒ 静态链 STL，so 自身自足，零外部 C++ 运行库依赖（蓝原/雷霆同款做法）。
#   复制自公共 Application.mk，只改 APP_STL 一行（2026-12-06）
APP_STL := c++_static
APP_CPPFLAGS := -std=c++17 -fexceptions -fpermissive
