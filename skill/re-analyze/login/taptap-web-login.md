# TapTap 强制网页登录

> 📍 re-analyze/login/taptap-web-login.md
> 🎯 改签后 TapTap 客户端 SSO 失败（签名不一致），需要强制走 WebView 网页登录

## ⚠️ 现行口径

**先做判断，再选路线。两条路线按「包内有没有 TapSDK 类可达」二选一，不要两套都上。**

| 情况 | 路线 | 落点 |
|---|---|---|
| 包内 `Lcom/taptap/sdk/*` **可直接搜到**（未加密、未藏进 payload） | **改包法**：静态改游戏 dex 的验签门闩与登录入口 | 见下方「改包法四步」 |
| TapSDK 在加密 payload / 壳内动态装载，**搜不到也改不了** | **运行时 SPI**：本游戏的 `GameHookImpl` 调 `TapLoginForceWeb` | `com.starry.magic.games/<game_id>/GameHookImpl.java` |

**签名/完整性校验**：签名处理统一走**改包法（静态改 dex）**。运行时签名伪装（`SignSpoof`）已于 2026-10-28 整体删除，**不要复活**——
它依赖隐藏 API 豁免，**Android 14 user 版真机必失败**（小米 M2102K1AC 实测 `E StarrySignSpoof: exemptHiddenApis(meta) failed`；只有雷电 userdebug 能过）。
蛋壳战机 1.2.1 首版误用旧法，用户当场点出——不要再犯。

- **改包法里的签名回灌是必需步骤**：把 `TapSignKit.getSign(Context)Ljava/lang/String;` 整段替换成官方证书指纹常量（`const-string` 官方
  `cert.der` 的 MD5），见下方四步表第 4 行。不回灌 ⇒ native `TapSDK-TapSdkCore` 初始化返回 1001「包名、签名错误」，登录链路直接断。
- **判据**：`TapSignKit.getSign` 的返回值等于官方证书指纹（官方证书从原包 `META-INF` 取 DER 算 MD5，命令见本文「官方证书指纹提取」节）。
- 底包无门闩类（如无 `GatekeeperRepository`、无 `TapSignKit`）就不需要处理。

### killer（B 轨运行时签名替换）的资产形态：必须 smali 源码入库

**铁律：killer 模板禁止以 `*.dex` 文件固化入库。** 仓库 `.gitignore` 有全局 `*.dex`（:164），
二进制**从未被 git 收录**；换机、清理、或换个工作区重出包时必然「缺 killer 模板」，
只能回头找斌哥包重新提取 —— 爆裂防线在 2026-12-01 已因此第三次复现。

| 项 | 规定 |
|---|---|
| 资产位置 | `04_scripts/{游戏}/assets/{tag}_killer_smali/mt/signature/*.smali`（13 份，MT ApkSignatureKillerEx 形态，可直接从任一已 smali 化的游戏复制） |
| 目录结构 | **根目录不要带 `bin/`**（`04_scripts/**/bin/` 同样被忽略）；构建时再 `cp -R src/. $WORK/smali/bin/` 还原成 `Lbin/mt/signature/...` |
| 可变输入 | 只有两项：**包名** 与 **官方证书 DER**；其余是固定源码 |
| 占位符 | `@@CERT_B64_WRAPPED@@`（base64 每 64 字符用字面 `\n` 折行）、`"@@PKG@@"` |
| 证书取法 | 优先 `META-INF/*.RSA`（v1）；现代包只有 v2/v3 时解析 `APK Sig Block 42` → id `0x7109871a`/`0xf05368c0` → signers → signed_data → certificates 取第一张 DER |
| 父类 | `.super Landroid/app/Application;`（跨包复用的模板会指向原包桥接类，不改 ⇒ `ClassNotFoundException` 被静默跳过，日志只有 `SignatureKiller absent`） |
| 断言（缺一不可） | `super=Application`、包名常量、证书 Base64 前缀、无 `mxyzt` 残留、无 `@@` 残留；有记录值时再断言 dex md5 |

- **反例（勿再犯）**：爆裂防线 1.02.01 把模板固化成 `assets/killer_template.dex`（md5 `6aaed994…`），
  `git log --all --diff-filter=A -- '*killer*.dex'` 零记录 ⇒ 1.03.01 重出时缺文件。2026-12-01 改为
  `assets/blfx_killer_smali`（13 份 smali）后恢复，`git check-ignore` 确认可入库。
- **现状盘点（2026-12-01）**：16 个游戏用 killer，15 个已有 smali 源 + 生成器；
  **仅失落城堡2** 仍只有 `surgical_slcb2_1.0.3.sh` 引用 `*_signature_killer.dex`，无生成器、无 smali 源 ⇒ 它下次重出包必再踩。
- **检查者**：生成脚本自身断言 + 新游戏评审看 `assets/*_killer_smali/` 是否存在（无独立机器关）。
- 来源：`10_docs/_templates/经验_killer_dex文本化重建_20261102.md`（正中靶心2 首次落地，2026-12-01 合并进本文）。

### 走 SPI 路线时（唯一正路，无例外）

```java
// com/starry/magic/games/<game_id>/GameHookImpl.java
public final class GameHookImpl implements GameHook {
    private static final String PKG = "com.xxx.yyy";
    @Override public void onActivityPreCreated(Activity a) {
        if (PKG.equals(a.getPackageName())) TapLoginForceWeb.onPreCreated(a);
    }
    @Override public void onActivityCreated(Activity a) {
        if (PKG.equals(a.getPackageName())) TapLoginForceWeb.onCreated(a);
    }
    @Override public String targetPackage() { return PKG; }
}
```

**四条硬性要求**（缺任一条补丁都会静默失效，784 轮全部踩过）：

1. **`app/proguard-rules.pro` 与 `app/inject-dex-rules.pro` 都必须有 `-keepnames class com.starry.magic.games.**`**。
   少改一个 ⇒ R8 把类改名成 `com.starry.magic.o/a` ⇒ 反射 ClassNotFound ⇒ 补丁从未执行。
   两个文件的一致性由 `check_framework_isolation.sh` 第 6 项机器校验。
2. **不要改 `StarryApp`/`StarryInitProvider`**：框架层不许出现单游戏逻辑（第 1 项校验会挡）。
3. **不要加任何包名白名单**：`TapLoginForceWeb` 的白名单已于 2026-11-11 整体删除。
   生效判据唯一＝「谁的 `GameHookImpl` 调了它」。目标判断写在实现类自己的 `isTarget()` 里。
4. **验证**：`logcat | grep -E 'game hook 已装载|game hook 未提供'`。
   必须看到 `game hook 已装载: …games.<id>.GameHookImpl`；看到「未提供」就是第 1 条没做。

### 正例

- **一念通天 784**（TapSDK 3.30.2 在加密 payload 内，改不了 dex）→ `games/yntt/GameHookImpl`，
  实测 `old-impl request forced -> client throws, web fallback`。
- **农场守护者**（无 TapTap）→ 不写这个类，框架退回空实现，零开销。

- 配方与坑：`10_docs/_templates/经验_TapTap改包法_验签弹窗与网页登录_20261028.md`
- 定案原文与落地记录：`10_docs/_state/规范变更日志.md`「2026-10-28 · TapTap 签名校验/登录改为「改包法」」
- 机器关：`04_scripts/_common/framework_entry_audit.sh` **[G]** + `04_scripts/_common/pre_install_gate.sh` **查12**
  （底包含 `GatekeeperRepository` 而成品同名 dex 与底包逐字节相同 ⇒ 直接 FAIL 拦装机）

改包法四步（锚点必须按**当前 SDK 版本**现取，不能跨版本抄）：

| # | 目标 | 已有实测锚点 |
|---|---|---|
| 1 | 验签/初始化门闩恒放行 | 绿梦 4.8.2：`InitializerServiceImpl.isGatekeeperLoadedSuccessfully` + `GatekeeperRepository`；蛋壳战机 `tap-login_release`：`InitializerServiceImpl.checkInitialize(Z)Z` / `checkLocalInitialize(Z)Z` 恒 true |
| 2 | 验签失败弹窗掐掉 | `GatekeeperRepository.showErrorToast(TapNetworkException)` → `return-void`（保留原 `.registers`） |
| 3 | 登录入口恒 Web | 绿梦：`LoginActivityImpl` 两处 handler → `WebHandler`；蛋壳战机：`DefaultTapLoginFragmentProvider.provide` 在 `aget v2,v3,v2` 后插 `const/4 v2, 0x3` |
| 4 | 签名回灌（必需） | `TapSignKit.getSign(Context)Ljava/lang/String;` 整段替换为 `const-string vX, "<官方 cert.der 的 MD5>"`（官方证书从原包 META-INF 取）。实测：不回灌 ⇒ native `TapSDK-TapSdkCore` 初始化返回 1001「包名、签名错误」，登录链路直接断（群侠传：幸存者 0.2.3.10，2026-11-15）；回灌后复测结论写实测 |

> 下面「登录诊断与授权边界」「三种 SDK 版本」保留为历史/按版本核对材料；其中 `SignSpoof`、`ClientLoginUtils` 等固定改法
> **不再作为新包的默认操作**（签名回灌除外，它是必需步骤），先看本节。

> 如果登录已经进到游戏登录服务器并返回错误码，先看 [server-rejection-triage.md](server-rejection-triage.md)，不要先把问题归因到 TapTap SSO 或 root 检测。

---

## 登录诊断与授权边界（合并 2026-09-05）

- **适用范围**：获授权项目的 TapTap 登录集成诊断；下述 4.8.1 仅指无限升级 11.266018 的项目记载，不泛化到 TapSDK 4.x。
- **历史证据**：[无限升级记录](../../../10_docs/无限升级/运行时dump与YAES破解_20260905.md) §八、§九。§八曾将工具类处理无效视作可忽略，§九随后记录实际渠道登录失败；应按时间线区分，不能只取早期结论。
- **历史事实（非本轮核验）**：记录将 SDK 归为 4.8.1，并记载 `ClientLoginUtils.isClientLogin` 路径处理无效、实际涉及 `internal/handlers/client/ClientLoginHandler.canHandle`。版本归属来自记录，本轮未核验依赖或 APK；这不是所有 4.x 的路由表。
- **诊断规则**：旧工具类仍存在不等于它参与执行。handler 路径须由当前构建的调用关系、选择条件和实际登录日志支持；仅搜到类名不能证明路由，证据不足为 **NOT PROVEN**。
- **支持配置**：先核对实际 SDK 依赖、渠道初始化、应用标识、包名、开发者后台登记的签名与当前构建身份；再按对应版本的官方文档核对回调和官方支持的客户端/Web 登录选项。未确认该版本提供的配置项，不臆造开关；配置不匹配交由有权限的维护者修正。
- **验证闭环**：在授权测试账户/构建上观察入口、路由、回调、成功与取消/失败结果及会话恢复。只看到 WebView 页面不等于登录成功，也不证明服务端授权有效。
- **授权边界**：登录路由改造只解决渠道校验失败，不替代游戏自身的账号与授权流程；登录是否成功以官方账号体系返回的结果为准。无法通过官方支持配置解决时保留失败证据并请求项目方支持。
- **旧文定位**：以下旧章节保留作历史材料，其中“必须 patch”“恒返回”等不是本次合并认可的通用操作指令；新任务以本节的诊断、官方配置和授权边界为准。“已合并”只表示经验已收录，不等于全部命题 PROVEN。

## 原因

改签后 APK 证书与 TapTap 客户端期望的签名不匹配 → TapTap SSO（客户端登录）失败。需要 patch SDK 让其 fallback 到 WebView 网页登录。

## 三种 SDK 版本

### 版本 1：新版 SDK（ClientLoginUtils）

**适用游戏**：追迹迷城、魂坠深境、虚无之刃、物质与魔法、长生天机降世

**patch 点**：
```
com.taptap.sdk.login.impl.utils.ClientLoginUtils.isClientLogin(Activity, Actions)
```
smali patch：恒返回 `false`
```smali
.method public static isClientLogin(...)Z
    .locals 1
    const/4 v0, 0x0
    return v0
.end method
```
SDK fallback 到 `WebLoginFragment` → 内嵌 WebView 登录。

### 版本 2：旧版 SDK（ClientLoginHandler）

**适用游戏**：消消英雄2、孤勇无双

**patch 点**：
```
com.taptap.sdk.login.internal.handlers.client.ClientLoginHandler.canHandle(Activity, LoginRequest)
```
smali patch：恒返回 `false`
handler 遍历 fallback 到 `WebHandler`。

### 版本 3：ActivityHandler 版本

**适用游戏**：物质与魔法、迷雾大陆

**patch 点**：
```
ActivityHandler.authorize
```
smali patch：恒抛 `ActivityNotFoundException("starry_force_web_login")`
异常后 fallback 到 `WebViewHandler`。

## 同时处理 TapSignKit

**必须**同时 patch `TapSignKit.getSign` → 固定返回原版 cert MD5（＝顶部四步表第 4 步「签名回灌（必需）」）。

否则 SDK 内部签名校验仍会失败。

## 官方证书指纹提取（原 SignSpoof 自检流程，2026-10-15 起）— 运行时类已删除（2026-10-28）

> ⚠️ `SignSpoof` 的**运行时**机制已从源码删除（类文件不在了，Android 14 user 版真机也必失败），不得复活。
> 但**官方证书指纹本身仍是改包法的必需输入**：第 4 步要把官方 `cert.der` 的 MD5 写进 `TapSignKit.getSign`，
> 下面这套 `openssl` 命令就是取该 MD5 的标准手法，新包照用。
> 另加一条判据：装机后 `StarrySignSpoof` 日志行数必须为 **0**（确认运行时伪装没有复活）。

改签包后 TapTap 用**本机 PackageManager 里的签名**去服务端核对，不一致即报：
`TapInitializer: 应用的包名、签名（certificate fingerprint）未在 TapTap 开发者中心正确配置`
→ `JuHeSDK TapTap CONFIG_ERROR: 包名、签名错误` → `TapTapException: SDK not initialized`。
⚠️ **症状里不出现「证书」字样**，只报 CONFIG_ERROR ⇒ 先自己验证书，别去查登录流程或服务端。

历史形态（运行时）：`SignSpoof` 按包名回灌官方证书 DER（每款游戏一段 `XXX_PKG` + `XXX_CERT_B64` + 一行 `fakes.put`）。
**现行形态（改包法）**：没有证书表，官方 MD5 直接写进 `TapSignKit.getSign` 的 `const-string`（四步表第 4 行）。
**回灌的指纹抄错一位就复现上面三条报错且极难定位**，故必须逐字节自检（历史形态往证书表里**追加**证书块同属允许的模式化操作，`AGENTS.md` 授权节）：

```bash
unzip -o -q <官方.apk> 'META-INF/*.RSA' -d /tmp/c
openssl pkcs7 -inform DER -in /tmp/c/META-INF/*.RSA -print_certs -out /tmp/c/cert.pem
openssl x509 -in /tmp/c/cert.pem -outform DER -out /tmp/c/cert.der
md5 -q /tmp/c/cert.der                                          # ① 官方 DER md5
apksigner verify --print-certs <官方.apk> | grep "MD5 digest"    # ② 必须与 ① 相等
# ③ Java 源里 XXX_CERT_B64 各段拼起来 base64 解码后的 md5 也必须相等
```

装机后判据（改包法包）：`StarrySignSpoof` 日志 **0 行**（运行时伪装未复活），且上述三条报错消失、`TapSignKit.getSign` 返回值等于 ① 的 MD5。

> 先例：见 `10_docs/保卫向日葵/审计_20261015.md` §3.3（727 B DER 逐字节相同，md5 `63e2fa89…`）。

## mocika 壳加密 DEX 处理

`classes.dex` 被 mocika 壳加密时：静态改不可行（无法重加密）、改运行时缓存 `c2.dex` 首次生效但重装即被覆盖
⇒ 走 `libstarry_magic.so` 内运行时 patch `ClientLoginHandler.canHandle`（Pine/ART hook）。

> 先例：见 `10_docs/虚无之刃/技能先例.md`。

## 弯路（不要踩）

- **`isTapTapInstalled` 改了无效**：这是渠道 SDK 的安装判断，非登录 SSO 判断，改了不会影响登录流程
- **`ClientLoginUtils.isClientLogin` 被多处调用**：但只有登录 handler 选择依赖它，改它不影响其他调用
- **新旧 SDK 混淆**：新版用 `ClientLoginUtils`，旧版用 `ClientLoginHandler.canHandle`，先确认游戏用哪个版本

## 验证方法

1. 安装改包后的 APK
2. 点击 TapTap 登录
3. 出现 WebView 登录页（而非跳转 TapTap App）= 成功
4. 网页登录可正常输入账号密码完成登录
