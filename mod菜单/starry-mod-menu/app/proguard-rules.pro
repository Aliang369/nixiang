# =============================================================================
#  星光菜单 APK 构建规则（2026-11-10 重写：从「禁止混淆」改成「定向混淆」）
#
#  ── 为什么改 ──
#  旧规则第一行是 `-dontobfuscate`，理由写着「apktool 只拷 com/starry/** smali，
#  R8 若混淆到 a.b 就不进包」。实测结论：**这个担心只对"重打包到平级包"成立，
#  对"改类名"不成立** —— 只要加 `-repackageclasses 'com.starry.magic.o'`，
#  被混淆的类仍留在 com.starry.magic 这棵子树里，`cp -R com/starry` 照样拷得到。
#  真正的硬约束只有一条：**外部按名字找进来的类不能被改名**（Manifest / native
#  FindClass / 注入脚本写进游戏 Manifest 的那些）。
#
#  ── 实测收益（132 个真实类，2026-11-10）──
#  466,588 B → 352,468 B（-24.5%）
#  120 个业务类 → com.starry.magic/o/A…（AuthClient / DeviceFingerprint /
#  NativeMenuController 等语义名全部消失）
#
#  ── 红线：下面这些必须 `-keep` 且**不带** allowobfuscation ──
#  ① AndroidManifest 组件（ClassNotFound 即闪退）
#  ② native FindClass/RegisterNatives 目标（so 里 OBFUSCATE 写死了类名）
#  ③ 注入脚本写进**游戏** Manifest 的 Application/Provider/AppComponentFactory
#  ④ JNI 方法名（与 native 的 RegisterNatives 字符串表对齐）
# =============================================================================

# ---- ① 本项目 Manifest 组件 ----
-keep class com.starry.magic.app.MainActivity { *; }
-keep class com.starry.magic.menu.MenuService { *; }
# 2026-11-23（勇士之心 P0/P1 实测）：JS 注入体用 jsb.reflection.callStaticMethod 按
# **全名** "com.starry.magic.cocos.YsxzHooks" 读写开关（getRet/getVal/logStatus）。
# 该类原本只被下面那条 `-keep,allowobfuscation class com.starry.magic.**` 兜住 ⇒ 被 R8
# 改名成 com.starry.magic.o.U0 ⇒ 运行时每帧 5000+ 次
# "Classloader failed to find class of com.starry.magic.cocos.YsxzHooks"，所有开关静默读 false。
# 必须按全名 keep（不带 allowobfuscation）。
-keep class com.starry.magic.cocos.YsxzHooks { *; }
# 2026-11-24（正中靶心2 1.10）：native `Zzbx2Mod.cpp:88` 按全名 FindClass + JS 反射
# "com.starry.magic.cocos.Zzbx2Hooks"，R8 兜底规则 allowobfuscation 会改名/删除 ⇒ 必须全名 keep。
-keep class com.starry.magic.cocos.Zzbx2Hooks { *; }
-keep class com.starry.magic.StarryInitProvider { *; }
-keep class com.starry.magic.boot.StarryInitProvider { *; }
# 二重螺旋（x86/houdini）：Manifest 按全名实例化，延迟加载 so 后再起 MenuService
-keep class com.starry.magic.boot.LateInitProvider { *; }
# 2026-11-29（蓝色星原）：Bootstrap 形态由主 dex 引导 smali 按全名反射
-keep class com.starry.magic.boot.Boot { *; }
# 签名块载具入口（游戏 dex 里的 Cargo 反射全名调用，R8 兜底规则会改名）
-keep class com.starry.magic.boot.CargoBoot { *; }
-keep class com.starry.magic.StarryApp { *; }
-keep class com.starry.magic.StarryAppCompFactory0 { *; }

# ---- ③ 注入脚本写进游戏 Manifest 的组件（按全名实例化）----
-keep class com.starry.magic.sign.StarryAppComponentFactory { *; }
-keep class com.starry.magic.sign.TapLoginForceWeb { *; }
-keep class com.starry.magic.sign.SignatureKiller { *; }
-keep class com.starry.magic.h5box.StarryH5Provider { *; }
-keep class com.starry.magic.h5box.CzbhzH5Provider { *; }
-keep class com.starry.magic.conch.DcslConchProvider { *; }
-keep class com.starry.magic.dwdlm.DwdlmAppComponentFactory { *; }
-keep class com.starry.magic.dwdlm.DwdlmApplication { *; }
-keep class com.starry.magic.dwdlm.DwdlmKillerFactory { *; }
-keep class com.starry.magic.dwdlm.DwdlmSignBridge { *; }
-keep class com.starry.magic.lvmeng.LvmengPayloadProvider { *; }
-keep class com.starry.magic.ltzj.DexInstaller { *; }
-keep class com.starry.magic.ltzj.NativeLinker { *; }
-keep class com.starry.magic.wgdzz.DexInstaller { *; }
-keep class dev.mars.secure.ProxyApplication { *; }

# ---- ② native 按类名找进来（so 里 OBFUSCATE 写死）----
-keep class com.starry.magic.bridge.ModBridge { *; }
# LateInitProvider 用 Class.forName 全名反射调用（延迟加载 so 的唯一入口）
-keep class com.starry.magic.ota.StarryNativeLoad { *; }
# 2026-11-25（黑暗领域 1.0 复刻实测）：13 个 Cocos 游戏 mod（HalyMod.cpp / DwctMod.cpp 等）
# native 侧 FindClass(OBFUSCATE("com/starry/magic/cocos/CocosJsBridge")) + GetStaticMethodID
# ("evalOnGLThread","(Ljava/lang/String;)V") 注入 JS。缺本规则时 R8 把它 repackage 成
# com.starry.magic.o.X ⇒ EvalJs 恒 false，日志只有「[Haly] JS sync deferred (install=0)」，
# 所有 JS 侧功能静默不装（dex 里搜 com/starry/magic/cocos/CocosJsBridge 命中 0）。必须全名 keep。
-keep class com.starry.magic.cocos.CocosJsBridge { *; }
# 2026-11-26（镇邪人 48572 出包实测）：注入进 games/classes7.dex 的 smali 按全名调
# Lcom/starry/magic/cocos/ZxrHooks;->getRet(I)Z / setRet(IZ)V / shouldSkipAd()Z，JS 侧还用
# jsb.reflection.callStaticMethod("com.starry.magic.cocos.ZxrHooks", ...)。缺本规则时 R8 把它改名
# （实测 mapping: com.starry.magic.cocos.ZxrHooks -> com.starry.magic.o.V0）⇒ 运行时 ClassNotFound，
# 免广告与开关读取静默读 false。必须全名 keep（不带 allowobfuscation）。
-keep class com.starry.magic.cocos.ZxrHooks { *; }

# 2026-12-09（造梦无双 1.34 vc79 出包实测）：native `ZmwsMod.cpp` 的
# `LoadAppClass("com.starry.magic.cocos.ZmwsHooks")` + GetStaticMethodID("setRet"/"clearAll")，
# JS 侧经 AppActivity.get_ret 全名调用；缺本规则时 R8 把它改名（实测 ZmwsHooks -> com.starry.magic.o.O0）
# ⇒ 四功能开关静默读 false。必须全名 keep（不带 allowobfuscation）。
-keep class com.starry.magic.cocos.ZmwsHooks { *; }

# 2026-12-09（造梦西游 zmxy 1.1.0）：native `LoadAppClass("com.starry.magic.cocos.ZmxyHooks")`
# + JS 拼接体经 AppActivity.get_ret/get_val 全名转发；缺本规则时 R8 改名 ⇒ 三功能静默读 false。
-keep class com.starry.magic.cocos.ZmxyHooks { *; }

# 2026-12-02（山海幻境 4.5 出包实测）：AppActivity 注入的 smali 按全名调
# Lcom/starry/magic/cocos/ShhjHooks;->getRet(I)Z / setRet(IZ)V，native 侧 LoadAppClass / FindClass
# 也按全名 "com.starry.magic.cocos.ShhjHooks" 取类；JS 侧 GXR 经 AppActivity.get_ret 读开关。
# 缺本规则时 R8 repackage+改名（实测 4.5 首轮 classes4.dex 内 cocos/ShhjHooks 命中 0，类被搬到 com/starry/magic/o/）
# ⇒ 运行时 ClassNotFound，三项战斗开关静默读 false。必须全名 keep（不带 allowobfuscation）。
-keep class com.starry.magic.cocos.ShhjHooks { *; }
# 魔法奇录：JS 侧 jsb.reflection.callStaticMethod("com.starry.magic.cocos.MfqlHooks", ...) 全名调用
-keep class com.starry.magic.cocos.MfqlHooks { *; }
# 2026-11-27（生存33天 1.0.24 v214 出包实测）：注入进 games/classes8.dex 的 smali 按全名调
# Lcom/starry/magic/cocos/Sc33Hooks;->getRet(I)Z / setRet(IZ)V / shouldSkipAd()Z，JS 侧还用
# jsb.reflection.callStaticMethod("com.starry.magic.cocos.Sc33Hooks","getAtkMul","()I") 全名调用。
# 缺本规则时 R8 把该类删/改名 ⇒ classes9.dex 内 Sc33Hooks 命中 0（模板 APK 同样 0），
# JMYBTActivity.get_ret/set_ret 与 SdkManager.shouldSkipAd 运行时 ClassNotFound，开关与免广告静默失效。
# 必须全名 keep（不带 allowobfuscation）。
-keep class com.starry.magic.cocos.Sc33Hooks { *; }

# 2026-11-26（镇邪人 48572 出包）：仅为让 clearFeaturePrefsIfListChanged 可作为「开关保存修复」的静态探针
# 存在（verify/静态验收按字节找该串）；Preferences 无任何外部按名调用（注入 smali 只按名引用 MenuService / ZxrHooks），
# R8 更名对运行时行为无害。故只保这一个方法名，不保类名。
-keepclassmembers class com.starry.magic.menu.Preferences {
    public static void clearFeaturePrefsIfListChanged(java.lang.String);
}

# ---- ③ 构建脚本按名引用：刷新链要往 BuildConfig 注入 MENU_STAMP（starry-menu:<commit>）
#       被 allowobfuscation+repackageclasses 改名成 com.starry.magic.o.a 后，注入脚本按名找不到 ⇒ 出包失败
#       （2026-11-10 实测）
-keep class com.starry.magic.BuildConfig { *; }

# ---- 2c. core.*：框架内部按 Class.forName 字符串找的类，必须保原名 ----
#      与 app/inject-dex-rules.pro 的 2b 节**必须保持一致**（check_framework_isolation.sh 校验）。
#      NativeLinker / NativeLoader 是 so 加载链路的一环，改名后 Class.forName 拿到空、
#      native 加载整条断（2026-11-11 实测）。
-keep class com.starry.magic.core.GameHook { *; }
-keep class com.starry.magic.core.GameHooks { *; }
# 2026-12-06（境界刀鸣 1.43）：games/<id>/GameHookImpl 以全名调用本类；
# R8 把本类改名后，分离编译的 hook dex 只能命中同名的空壳，强网页登录静默失效。
-keep class com.starry.magic.core.TapTapWebLogin { *; }
-keep class com.starry.magic.core.NativeLinker { *; }
-keep class com.starry.magic.core.NativeLoader { *; }
-keep,allowobfuscation class com.starry.magic.core.** { *; }

# ---- 2b. 单游戏 SPI：框架用 Class.forName("com.starry.magic.games.<game_id>.GameHookImpl")
#       反射装载（core/GameHooks.resolve）。类名是**按约定字符串找进来**的，改名即 ClassNotFound，
#       该游戏的 Java 侧补丁会静默不生效 —— 本作 784 轮实测：只加 GameHookImpl 不补此规则时，
#       dex 里连 com/starry/magic/games/ 都搜不到（全被 repackage 到 com.starry.magic.o/）。
#       与 app/inject-dex-rules.pro 的 2b 节保持一致；那边服务 javac+d8 路径，这边服务 gradle 路径。
#       只保类名与无参构造，方法体照常可混淆（框架只经 GameHook 接口调用）。
-keepnames class com.starry.magic.games.** { *; }
-keepclassmembers class com.starry.magic.games.** {
    <init>();
}

# ---- 其余全部：保留（防 shrink 掉反射用到的），但**允许改名** ----
-keep,allowobfuscation class com.starry.magic.** { *; }

# ---- ★ 不重打包到平级包：57 个注入脚本用 `cp -R com/starry` 只拷这棵子树 ----
-repackageclasses 'com.starry.magic.o'

# ---- ④ JNI 方法名与 JS 桥 ----
-keepattributes JavascriptInterface
-keepattributes *Annotation*,Signature,InnerClasses,EnclosingMethod
-keepclassmembers class * {
    @android.webkit.JavascriptInterface <methods>;
}
-keepclasseswithmembernames class * {
    native <methods>;
}

# ---- 构建期生成物（R / BuildConfig 由 aapt2 产出）----
-dontwarn com.starry.magic.R
-dontwarn com.starry.magic.R$*
-dontwarn com.starry.magic.BuildConfig
-dontwarn javax.annotation.**
