# 逆向提取玩法 Hook 点 — 总入口

> 📍 路径：`re-extract/SKILL.md`
> 🎯 触发场景：拿到一个游戏 APK（可能有斌哥改包也可能没有），需要提取玩法 Hook 点

---

## 第一步：判断改包家族（斌哥 / 老木）

先检查斌哥特征，命中 **任意一条** 即判定为斌哥包：

| 检测项 | 特征 |
|--------|------|
| APK 签名 | `CN=binge2.keystore` |
| lib 目录 | `libSDKloading.so`（大小变体 586KB~23.7M 均有，勿用大小排除） |
| lib 目录 | `libtoolChecker.so`（RootBeer） |
| lib 目录 | 伪装 so：`libcodec2_server.so`（导出 `initUnitySdk`）/ `libunityluac.so`（瘦壳变体特征） |
| lib 目录 | **`libwbmod.so`（约 3.4MB，仅导出 `JNI_OnLoad`）＝新版 WB 菜单**，见 [binge-menu-v2-wb.md](./binge-menu-v2-wb.md) |
| 菜单 dex | **`bin/wb/WB`（73 类，dex 自绘悬浮窗）＝新版 WB 菜单**；旧版是 `com.android.support.*` |
| Application | `KillerApplication193` / `SignatureSpoof` / `com.srp.patch.Init`（SRPatch 变体）/ `com.pengyou.cloneapp.SplashActivity`（双开容器）等 |
| 嵌套原包 | `assets/base.apk`（全壳有，瘦壳无；与外层包 libil2cpp 字节一致，静态 dump 用它更干净） |
| 远程菜单 URL | `https://menu-1255602259.file.myqcloud.com/game/<id>.html` |
| shared_prefs | `{pkg}_preferences.xml` 含 boolean `"0"`/`"1"`/`"2"` |
| 壳配置 | `shell_config.xml` / `shell_protected*.xml`（全壳有，瘦壳无） |
| 免责声明邮箱 | `bg888@188.com` |
| Java 桥 dex | `com.android.support.{Main,Menu,Preferences,BinGe,BUFF}`（含 `kaiguan` 开关字段） |

**Application 名不能作为斌哥壳判定依据**（会出换名变体，如 `com.srp.patch.Init` + `libSRPatch.so` / `SRPatch_config.json`）：判定以**签名 + so + 免责邮箱的组合**为准，Application 变体只作线索。斌哥包与嵌套原包 `libil2cpp.so` 字节一致（2026-08-25 实锤）→ 玩法靠运行时 Hook，静态 dump 直接用嵌套原包，别用带壳外层。

### 有斌哥包 → 走 `binge-memdiff.md`

这是最通用的路径，**70% 以上游戏走这条**。斌哥壳已内置菜单功能开关，通过差分即可提取所有 Hook 点。

> **先分变体**：看到 `libwbmod.so` + `bin/wb` ⇒ 走 [binge-menu-v2-wb.md](./binge-menu-v2-wb.md)（新版 WB 菜单：文案表 `WBTCFG01` 可直接解密、功能项数看 `WB.ACTIONS`、逻辑直接打热更 DLL）；看到 `libSDKloading.so` + 单 native `Changes(...)` ⇒ 走下面的 memdiff。两套证据别混写。

→ **下一步：[binge-memdiff.md](./binge-memdiff.md)**（已升级为决策树版：先查固定不变量速查表和**斌哥游戏档案表**——同游戏版本未变直接复用历史 hook 点；未命中再按引擎分流 A 注入 JS 提取 / B 磁盘 vs 内存 diff / C 三态 memdiff / D HybridCLR 方法名过滤；解密按需触发，禁止默认解密）

### 有老木菜单 → 先走 `laomu-static-capture.md`

先看 `libLaoMu.so` / `libLaoMuXs.so`、`com.android.support.LaoMu|Main|Menu|Preferences`、
`LaoMuXs0.LaoMuXS` 和菜单脚本的 `window.injectedObject` 组合。命中后按
**菜单桥参数 → 连续状态槽 → Hook 页 → 最终游戏函数**反推；菜单文案和函数名只作候选。

**静态优先**：先按 [laomu-static-capture.md](./laomu-static-capture.md) 拆包、解菜单配置、列抓点表，再在自己的菜单里直接实现；星光实现不依赖 LaoMu 菜单运行时。菜单 HTML/加密载荷不在包内时，才用 [laomu-mod-extract.md](./laomu-mod-extract.md) 的只读运行期补证与 Hook 页反汇编。RVA、base、状态地址不跨版本复用。

→ **[laomu-static-capture.md](./laomu-static-capture.md)**（静态优先） / **[laomu-mod-extract.md](./laomu-mod-extract.md)**（只读补证）

---

## 特例：已有星光包在跑，游戏内热更后功能失效

**不要重走抓点全流程，也不要先怀疑 native 偏移。** 先做"三查分流"（资源版本 / 核心 so SHA /
玩法分包是否只在热更目录），确认是 JS 指纹漂移后走：

→ **[hotupdate-fingerprint-recheck.md](./hotupdate-fingerprint-recheck.md)**
（只读重抓先量后拉 → 解密 key 复用 → 离线复现发现逻辑**先校准基线** → 判定表三组对照
定位漂移 → 两级指纹修复 → 装机后两个 REPORT 分工判据）

指纹写法铁律见 `../re-implement/hook-rules.md` §24（禁止写死会被混淆器改名的短标识符）。

---

## 第二步（无斌哥包）：按引擎走 from-scratch 路径

| 特征文件 | 引擎 | 玩法路径 | 跳转 |
|----------|------|----------|------|
| `libil2cpp.so` + `global-metadata.dat` | Unity IL2CPP (AOT) | Dobby hook RVA | [il2cpp-from-scratch.md](./il2cpp-from-scratch.md) |
| `libcocos2djs.so` + `.jsc` | Cocos Creator JS | evalString hook | [cocos-js-from-scratch.md](./cocos-js-from-scratch.md) |
| `libxlua.so` + `.bundle` | Unity + xLua | LuaEnv.DoString | [xlua-from-scratch.md](./xlua-from-scratch.md) |

> xLua 且**静态面无 Lua**（打包产物是哈希名 bundle / 中文串零命中）或要「读懂判定逻辑」而不只是写开关时，
> 直接看 [xlua-from-scratch.md](./xlua-from-scratch.md) **§十二 运行时解密 dump + 定制头 Lua 5.3 字节码**
> （先 `xxd -l 32` 看头 → `04_scripts/_common/lua/lua53_dis.py` 反汇编 → 定位门控后走
> [../re-implement/unlock-pattern.md](../re-implement/unlock-pattern.md) **模式三**）。

### HybridCLR 检测（重要！）

**检测条件**：`libil2cpp.so` + `global-metadata.dat` 都在，但 Il2CppDumper dump 后找不到玩法相关方法（如 `ChangeHP`、`DeductHP`、`GenerateDamage` 等）。

**补充检测**：
- APK 内有 `GameLogic.dll.bytes` / `Assembly-CSharp.dll`（文件头 `QK` = 加密标记）
- 运行时内存中出现 `MZ` + PE 头（.NET 程序集特征）

→ 这是 HybridCLR 热更，走 [hybridclr-runtime.md](./hybridclr-runtime.md)

### 其他情况

| 情况 | 处理 |
|------|------|
| `libcocos.so` + Creator 3 | Cocos Creator 3，hook `CocosJavascriptJavaBridge.evalString`，参考 cocos-js 流程 |
| 无 `libil2cpp`/`libcocos` | 可能是双开壳，检查 Application 是否 `com.pengyou.cloneapp.SplashActivity`，attach guest 进程分析 |
| 百度加固 `libbaiduprotect.so` | DEX 被壳加密，不要改壳加密的 DEX，运行时壳解密后才有真实 DEX |

---

## 通用前置准备

1. **设备清理**：每次开始前跑 `cleanup_device_re_residue.sh`，清 frida/ptrace/KSU umount 残留
2. **KSU /proc/pid/mem dump 法**：所有动态分析用 KSU + `memdump64`，**不用 Frida**（壳反调试会杀进程）
3. **Il2CppDumper**：Unity 游戏必备工具，输入 `libil2cpp.so` + `global-metadata.dat`，输出 `dump.cs` + `script.json`

## 文件索引

| 文件 | 说明 |
|------|------|
| `binge-menu-v2-wb.md` | **新版 WB 菜单**（`libwbmod.so` + `bin/wb`）识别、`WBTCFG01` 文案解密步骤、直接打热更 DLL 的抓点路径；与旧版 `libSDKloading` 的区分表 |
| `binge-memdiff.md` | 斌哥壳抓点决策树（最核心：速查表 + 游戏档案表 + A/B/C/D 四路径 + 解密按需触发） |
| `laomu-static-capture.md` | 老木静态抓点：拆包解菜单、跨过菜单开关、私有菜单直接复刻；静态缺口用缓存/只读补证 |
| `laomu-mod-extract.md` | 老木菜单抓点：菜单桥参数、状态槽、Hook 页和最终函数的闭环验证 |
| `hotupdate-fingerprint-recheck.md` | **热更后功能失效**的指纹漂移重校（三查分流 + 先量后拉 + 离线复现先校准基线 + 两级指纹） |
| `il2cpp-from-scratch.md` | Unity IL2CPP 从零抓点 |
| `cocos-js-from-scratch.md` | Cocos JS 从零抓点 + jsc 解密 |
| `hybridclr-runtime.md` | HybridCLR 热更抓点 |
| `xlua-from-scratch.md` | xLua 抓点（§十二＝运行时解密 dump + 定制头 Lua 5.3 字节码 + 工具 `04_scripts/_common/lua/`） |
