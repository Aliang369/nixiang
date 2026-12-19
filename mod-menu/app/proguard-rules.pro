# 菜单 UI 全部由代码构建，没有 XML 布局反射入口，也没有 JNI 回调。
# 保留宿主契约的实现类：后续游戏适配层可能通过反射/服务加载方式挂载 MenuHost。
-keep class * implements com.starry.menu.model.MenuHost { *; }
# 保留模型数据的字段名：清单/状态后续可能通过 JSON 或跨进程协议传输。
-keepclassmembers class com.starry.menu.model.** { <fields>; }
# GuardNative 由 JNI_OnLoad RegisterNatives 按固定类名/方法名绑定，禁止 R8 改名。
-keep class com.starry.menu.host.guard.GuardNative { *; }
# 不保留源码行号以外的调试信息，不保留日志调用。
-assumenosideeffects class android.util.Log { public static *** d(...); public static *** v(...); public static *** i(...); }
