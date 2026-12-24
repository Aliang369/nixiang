# APKSecure 加固壳（dev.mars.secure + libsecret.so）

> 📍 re-analyze/protection/apksecure-shell.md
> 🎯 触发：包内见 `dev.mars.secure.ProxyApplication` / `StubActivity` / `StubProvider`、`libsecret.so`、`assets/apksecuresolib/<abi>/libcocos2djs.so`（加密引擎）、`assets/apksecurefile`。
> 实测样本：APKSecure 加密壳代（1.0.4 / 1.0.6 / 1.0.7 同族，方法跨版本通用；偏移按版本反推，不写死）。

## 识别特征

- Manifest：`android:name="dev.mars.secure.ProxyApplication"`，launcher `dev.mars.secure.StubActivity`，`dev.mars.secure.StubProvider$S0..S63` 一大排
- `lib/<abi>/libsecret.so` 导出 `SecShell_IsDirty` / `SecShell_FailedMask` / `SecShell_CheckedMask` / `SecShell_IsReady` / `SecShell_Require` / `SecShell_BridgeConnect` / `SecShell_SetKillPolicy`
- `assets/apksecuresolib/<abi>/libcocos2djs.so` 是**加密的引擎 so**（明文 30MB 级，加密态 ~10MB 级）；`assets/apksecurefile` 为载荷容器
- 运行期 `dev_mars_native` 日志：`[secure] phase attach-begin` … `[secure] phase app-ready`；`[secure] detect <name>=pass|fail`
- 壳在 `attachBaseContext` 阶段脱壳，自己 new 出**真 Application**（`com.bingo.cocos.bridge.BingoApplication` 之类）并替换 `ActivityThread` 的 mInitialApplication / LoadedApk.mApplication

## 启动链（1.0.7 实测）

```
AppComponentFactory(manifest) → ProxyApplication.<clinit> System.loadLibrary("secret")
 → ProxyApplication.attachBaseContext → native onAttachBaseContext
     attach-begin → anti-debug → check-app-class → self-text-check → integrity-check
      → check-package → check-signature → so-decrypt → dex-load → attach-done
 → ProxyApplication.onCreate → native onShellCreate（nativeAsyncPending() 时推迟到 StubActivity）
 → StubActivity.onCreate: nativeIsPayloadFatal()? → 弹「安装包已被修改或损坏」→ 5s 后 exitProcess
     nativeIsAsyncPending()? → nativeAwaitAsyncLoad → finishBoot → ProxyApplication.a(I)/onShellCreate → startRealLauncher
 → 真 AppActivity → 引擎加载 → evalString splice
```

## 打法（跨版本通用）

### 1. 签名派生密钥 → 必须在 attachBaseContext 之前挂「运行时签名伪装」

- 壳用运行时签名派生 key 解 `apksecuresolib` / payload；改签后必须让本进程的签名查询回**官方证书**。
- 最早可用的 Java 入口是 **`android:appComponentFactory`**（API 28+，框架在 new Application 之前调用）。`ContentProvider` 太晚（attachBaseContext 已过）。
- 写一个 **killer-only** 的 `AppComponentFactory`：`instantiateApplication` 里 `Class.forName("bin.mt.signature.KillerApplication193", true, cl)` 后 `super.instantiateApplication(cl, className)`；其它组件方法不覆写（走框架默认）。
  - 不要 `Class.forName("androidx.core.app.CoreComponentFactory")` 反射委托：壳包常常没有 androidx，每个组件一次 `ClassNotFoundException` 刷屏。
  - 不要启动看门狗、不要写壳的状态字、不要替换 Application。
- killer dex 放 `classes3.dex`（官方只有 classes.dex，classes2 给 bootstrap），由 `build_killer_dex_*` 从参数化 smali 重建。

### 2. 壳读签名的路径可能不是 PackageManager

- 两种：① `PackageManager.getPackageInfo(...GET_SIGNING_CERTIFICATES)` → `signingInfo.getApkContentsSigners()`（被 killer 覆盖）；② 壳自己读 `base.apk` 的 APK Signing Block / 文件侧签名（改签后的 StarryMagic → 必失败）。
- 用字符串 xref 找 `SigningInfo` / `getApkContentsSigners` / `getPackageInfo` 的引用，看默认走哪条。走文件侧就 **patch 一个条件跳转强制走 PackageManager 路径**（例：`tbz w0,#0,<file-path>` → `b <pm-path>`）。
- 验证（强制日志后）：`runtime sig SHA-256=<官方> expect=<官方>` → `detect check-signature=pass sha256`。

### 3. 自检结果 → 状态字 → 生命周期门（别盲 NOP）

- 用导出符号反汇编序言（`adrp` + `ldr w,[x,#imm]`）反推状态字地址；不要硬编码 RVA。
- 生命周期门（`lifecycle-gate(onShellCreate/before-onCreate)`）常见判据：`checks-ran 标志 != 0 && dirty == 0` 才调用真 `Application.onCreate`。
- 自检失败（改签 / 改 Manifest / 改 .text 自文本校验）会 `dirty=1` ⇒ 只 NOP **dirty 置位**的那条 store。
- **不要** NOP「自检已跑」标志的那条 store（例：`str w9,[x8,#0xf00]`）：NOP 后 gate 判 0 → 真 Application.onCreate 被跳过 → 症状是 `PluginHelper.app==null` / `http baseUrl empty` / SDK 参数空，而不是崩溃。
- **不要**再用常驻线程每 1ms 清 dirty/failedMask 的旧看门狗：新壳状态字语义变了（写 0x6bef8=1 会走进 FailedMask 的脏分支），而且与门打架。现行做法 = **最小二进制补丁（1–2 条指令，共几字节）**。

### 4. 别抹壳的失败出口

`StubActivity.exitProcess` 改 `return-void` 只会把「安装包已被修改或损坏」的对话框留在屏上（5 秒后不再退出、也不进游戏）；要治 payload-fatal 的根因，不是抹出口。`classes.dex` 保持官方原样（不 patch smali）。

### 5. 强制日志（诊断构建，不进正式包）

壳 native 日志默认被 gate 函数挡（形如 `mov w0,#0x400; b <check>`）。把它改成 `mov w0,#1; ret` → 能看到 `detect ...=pass/fail`、`phase ...`、`runtime sig`。诊断补丁（log gate / 强制分支）只用于诊断构建，正式包只留必要的最小补丁。

### 6. 成功判据（logcat）

- `SignatureKiller mounted` → `[secure] phase app-ready` → 真 `AppActivity` attached
- `hooked se::evalString @0x…` → `logic splice #1 … assets/main/index.js`、`logic splice #2 … assets/game/index.js`（battleLogic 进战斗再 splice）
- 真 Application.onCreate 正常（PluginHelper / SDK 初始化无 NPE）

### 7. 外壳别动、只做加法

- 官方 `classes.dex` 原样；新增 `classes2.dex`（bootstrap：`*InitProvider` + `*PayloadLoader` + `*Hooks` + `*AppComponentFactory`）、`classes3.dex`（killer）、`lib/arm64-v8a/libstarryguard.so`、`assets/starry_guard_pin.json`
- Manifest 只加：`android:appComponentFactory="…YszxAppComponentFactory"`（只挂 killer）+ 一个 InitProvider（XGYX 薄引导：`GuardBoot.verifyAndParse` → 读 APK Signing Block `XGYX` → menu.apk / lib*_hook.so / meta.json → load → overlay）
- 载荷走 APK Signing Block `XGYX`（新 mod-menu 形态，见 `skill/starry-mod` 与其它游戏新菜单交付文档）

## 补丁工程纪律

- 补丁脚本对输入 sha256 硬断言；每条补丁校验原指令字；输出 diff 字节数断言；只改必要的字节。
- 记录**语义**（哪条 store / 哪条 branch、状态字含义）而不是只记偏移；换版本重新反推。
- 诊断与正式分离：诊断构建可以多打（log gate / 强制分支）；正式包只保留让壳走通的最小补丁。

## 相关

- 总纲：`_总纲_加固与校验全体系.md`（复合保护表）
- 上报合理化（反作弊上报）：`re-implement/anti-cheat-pattern.md` 模式七
- 签名块载荷 / 新菜单：`starry-mod/SKILL.md`；签名块壳识别：`re-extract/binge-menu-v2-wb.md`