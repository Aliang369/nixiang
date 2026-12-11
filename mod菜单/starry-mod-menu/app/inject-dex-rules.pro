# =============================================================================
# 注入 dex 混淆通道（2026-11-10 建立）
#
# 背景：注入进游戏包的 dex 有两条产出路径 ——
#   ① `apktool d` → 拷 `com/starry/**` smali → `apktool b`（57 个存量游戏走这条）
#   ② `javac + d8` 裸编译直接产出 classesN.dex 塞进 zip（农场守护者等走这条）
# 两条路径**都不经过 R8**（app/build.gradle 的 minifyEnabled 只作用于 release APK，
# 而注入链根本不跑 gradle），所以注入 dex 一直是**明文**：
#   用 strings 就能读出 /auth/grant、https://<IP>、AuthClient、DeviceFingerprint、
#   NativeMenuController、GRANT_RENEW_* 等 —— 等于把卡密协议的说明书交给破解者。
#
# 本文件给两条路径共用一份 `-keep` 规则，交给 R8 混淆。
#
# ★ 必须 keep 的只有「外部按名字找进来」的类，四类：
#   1. AndroidManifest 里的组件（ClassNotFound 直接闪退）
#   2. native FindClass / RegisterNatives 目标（so 里写死的类名）
#   3. 注入脚本写进**游戏** AndroidManifest 的组件与 Application/Provider/Factory
#   4. 反射 / 序列化（org.json 反射 setter、Bundle key 对应的 bean）
# 其余（业务实现、网络、界面细节）全部可混淆。
#
# ★ JNI 方法名本身**不改**（`-keepclasseswithmembernames class * { native <methods>; }`
#   保证 native 方法名对齐 RegisterNatives 的字符串表）。混淆的收益是**类名与人可读
#   的业务字符串**，不是 JNI 方法名 —— 后者一旦改了，so 里的 string 表也得同步改，
#   收益远小于风险。
# =============================================================================

# ---- 1. 组件：Manifest 按全名实例化，混淆即崩 ----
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
-keep class com.starry.magic.menu.net.CdnVpnService { *; }
-keep class com.starry.magic.StarryInitProvider { *; }
-keep class com.starry.magic.boot.StarryInitProvider { *; }
# 二重螺旋（x86/houdini）：Manifest 按全名实例化，延迟加载 so 后再起 MenuService
-keep class com.starry.magic.boot.LateInitProvider { *; }
# 2026-11-29（蓝色星原）：Bootstrap 形态由主 dex 引导 smali 按全名反射
-keep class com.starry.magic.boot.Boot { *; }
-keep class com.starry.magic.StarryApp { *; }
-keep class com.starry.magic.StarryAppCompFactory0 { *; }

# 注入脚本写进游戏 Manifest 的 Application / ContentProvider / AppComponentFactory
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
-keep class com.starry.magic.sign.SignatureKillerBootstrap { *; }
# 11 个 build_dex 脚本的字节自检都断言本类按原名存在（`b'com/starry/magic/ota/StarryNativeLoad'`），
# 且它是 native 加载入口被 StarryApp / StarryInitProvider 早期调用 —— 改名后自检失败即挡发布。
-keep class com.starry.magic.ota.StarryNativeLoad { *; }
-keep class com.starry.magic.ltzj.DexInstaller { *; }
-keep class com.starry.magic.ltzj.NativeLinker { *; }
-keep class com.starry.magic.wgdzz.DexInstaller { *; }
-keep class dev.mars.secure.ProxyApplication { *; }

# ---- 2. native 按类名找进来（so 里 OBFUSCATE 写死，不能改） ----
-keep class com.starry.magic.bridge.ModBridge { *; }
# 2026-11-25：Cocos 游戏 mod 的 JS 注入桥，native FindClass 全名 + evalOnGLThread。
# 与 proguard-rules.pro 的 ② 节必须保持一致；缺失时 EvalJs 恒 false（install=0）。
-keep class com.starry.magic.cocos.CocosJsBridge { *; }
# 2026-11-26（镇邪人 48572 出包实测）：注入进 games/classes7.dex 的 smali 按全名调
# Lcom/starry/magic/cocos/ZxrHooks;->getRet(I)Z / setRet(IZ)V / shouldSkipAd()Z，JS 侧还用
# jsb.reflection.callStaticMethod("com.starry.magic.cocos.ZxrHooks", ...)。缺本规则时 R8 把它改名
# （实测 mapping: com.starry.magic.cocos.ZxrHooks -> com.starry.magic.o.V0）⇒ 运行时 ClassNotFound，
# 免广告与开关读取静默读 false。必须全名 keep（不带 allowobfuscation）。
-keep class com.starry.magic.cocos.ZxrHooks { *; }

# 2026-12-02（山海幻境 4.5 出包实测）：AppActivity 注入的 smali 按全名调
# Lcom/starry/magic/cocos/ShhjHooks;->getRet(I)Z / setRet(IZ)V，native 侧 LoadAppClass / FindClass
# 也按全名 "com.starry.magic.cocos.ShhjHooks" 取类；JS 侧 GXR 经 AppActivity.get_ret 读开关。
# 缺本规则时 R8 repackage+改名（实测 4.5 首轮 classes4.dex 内 cocos/ShhjHooks 命中 0，类被搬到 com/starry/magic/o/）
# ⇒ 运行时 ClassNotFound，三项战斗开关静默读 false。必须全名 keep（不带 allowobfuscation）。
-keep class com.starry.magic.cocos.ShhjHooks { *; }
# 2026-12-09（造梦西游 zmxy 1.1.0）：native LoadAppClass + JS get_ret/get_val 全名读取开关。
-keep class com.starry.magic.cocos.ZmxyHooks { *; }
# 魔法奇录：JS 侧 jsb.reflection.callStaticMethod("com.starry.magic.cocos.MfqlHooks", ...) 全名调用
-keep class com.starry.magic.cocos.MfqlHooks { *; }
# 2026-11-27（生存33天 1.0.24 v214 出包实测）：注入进 games/classes8.dex 的 smali 按全名调
# Lcom/starry/magic/cocos/Sc33Hooks;->getRet(I)Z / setRet(IZ)V / shouldSkipAd()Z，JS 侧还用
# jsb.reflection.callStaticMethod("com.starry.magic.cocos.Sc33Hooks","getAtkMul","()I") 全名调用。
# 缺本规则时 R8 把该类删/改名 ⇒ classes9.dex 内 Sc33Hooks 命中 0（模板 APK 同样 0），
# classes8.dex 的 invoke-static 目标不存在 ⇒ 运行时 ClassNotFound，开关与免广告静默失效。
# 与 proguard-rules.pro 的 ② 节必须保持一致。
-keep class com.starry.magic.cocos.Sc33Hooks { *; }

# 2026-11-26（镇邪人 48572 出包）：仅为让 clearFeaturePrefsIfListChanged 可作为「开关保存修复」的静态探针
# 存在（verify/静态验收按字节找该串）；Preferences 无任何外部按名调用（注入 smali 只按名引用 MenuService / ZxrHooks），
# R8 更名对运行时行为无害。故只保这一个方法名，不保类名。
-keepclassmembers class com.starry.magic.menu.Preferences {
    public static void clearFeaturePrefsIfListChanged(java.lang.String);
}

# ---- 2b. 单游戏 SPI：框架用 Class.forName("...games.<game_id>.GameHookImpl") 反射装载 ----
#      2026-11-11 新增。这两个包名/类名是「按约定名找进来」的又一类，必须保原名保结构，
#      否则改名后 GameHooks.resolve() 永远 ClassNotFound ⇒ 该游戏的 Java 侧补丁静默不生效。
#      注意：*只* 保留类名与无参构造，方法体照常可混淆（框架只通过 GameHook 接口调）。
-keep class com.starry.magic.core.GameHook { *; }
-keep class com.starry.magic.core.GameHooks { *; }
# 2026-12-06（境界刀鸣 1.43）：games/<id>/GameHookImpl 以全名调用本类；
# R8 把本类改名后，分离编译的 hook dex 只能命中同名的空壳，强网页登录静默失效。
-keep class com.starry.magic.core.TapTapWebLogin { *; }
# ★ 这两个类**只能**按原名保留：框架用 Class.forName("<全名>") 字符串找它们，
#   改名后字符串对不上 ⇒ so 加载链路整条断（2026-11-11 实测：改成 allowobfuscation 后
#   dex 里连 `com/starry/magic/core/NativeLinker` 都搜不到，直接注入即 UnsatisfiedLinkError）。
-keep class com.starry.magic.core.NativeLinker { *; }
-keep class com.starry.magic.core.NativeLoader { *; }
-keep,allowobfuscation class com.starry.magic.core.** { *; }
-keepnames class com.starry.magic.games.** { *; }
-keepclassmembers class com.starry.magic.games.** {
    <init>();
}

# ---- 3. 反射 / 序列化 / JS 桥 ----
-keepattributes JavascriptInterface
-keepattributes *Annotation*,Signature,InnerClasses,EnclosingMethod
-keepclassmembers class * {
    @android.webkit.JavascriptInterface <methods>;
}
# org.json 反射写 bean（admin/portal 相关响应解析）
-keepclassmembers class * {
    public void set*(...);
}

# ---- 4. JNI 方法名对齐（只保成员名，不保其余部分）----
-keepclasseswithmembernames class * {
    native <methods>;
}

# ---- 5. 不警告三方可缺依赖 ----
-dontwarn javax.annotation.**
-dontwarn org.slf4j.**
-dontwarn kotlin.**
-dontwarn com.google.**
-dontwarn okhttp3.**
-dontwarn okio.**

# ---- 6. 构建期生成物（R 类由 aapt2/gradle 产出，离线跑 R8 时不存在）----
#      注入链用 javac+d8 离线编译，R 由构建脚本补桩；R8 只要不因缺类报错即可。
-dontwarn com.starry.magic.R
-dontwarn com.starry.magic.R$*
-dontwarn com.starry.magic.BuildConfig

# ---- 7. ★ 关键：禁止重打包到平级单字母包 ----
# 注入链有 57 个脚本用 `apktool d` 后 `cp -R <smali>/com/starry` 只拷 **com/starry 这一棵子树**。
# R8 默认会把类重打包到 `k/`、`d/`、`c/` 这类顶层短包 ⇒ 拷不进游戏包 ⇒ 运行时 ClassNotFound。
# 收窄重打包：强制被混淆的类仍落在 com.starry.magic.** 之下，只混淆最后一段类名。
# 代价＝包路径仍暴露 "starry/magic"，但那是包名（已知），收益仍成立：
# 业务类名、方法名、字段名、字符串常量该混淆的照混淆。
-repackageclasses 'com.starry.magic.o'

# ---- 8. 只混淆，不裁剪 ----
# 注入包里有大量「按名/反射/字符串"找进来」的调用（JS 桥、prefs key、
# 部分 H5/Cocos 动态入口），静态可达性分析看不到这些引用。
# R8 默认会 shrink ⇒ 静默删掉"看起来没人用"的类 ⇒ 进游戏才 ClassNotFound。
# 注入 dex 体积本来就只有几百 KB，省这点不如保命。
-dontshrink
-dontoptimize
