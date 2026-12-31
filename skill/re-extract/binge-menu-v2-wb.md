# 斌哥「新版 WB 菜单」识别与快速抓点

> 适用：签名 `CN=binge2.keystore` + 菜单 dex 为 `bin.wb` + `libwbmod.so` 的改包（2026-11 起遇到的新形态）。
> 与旧版（`libSDKloading.so` + 单 native `Changes(...)`）**不是一套东西**，别按旧版路数找，也别把两者的证据混着写。
>
> **强制规则（2026-12-22 用户定）**：从斌哥改包获取的抓点功能实现，必须 1:1 按照抓点（hook 列表与 handler 语义）实现，禁止夹杂任何个人想法和修改；若斌哥的功能实现本身确有问题，仅由人工确认后再按新方法调整，禁止提前私自篡改。

## 0. 两版先分清

| 维度 | 旧版（libSDKloading 系） | 新版（WB 系） |
|---|---|---|
| 判定 so | `libSDKloading.so`（586KB~23MB）、`libtoolChecker.so` | **`libwbmod.so`（约 3.4MB，仅导出 `JNI_OnLoad`）** |
| 菜单 dex | `com.android.support.{Main,Menu,Preferences,BinGe,BUFF}` | **`bin/wb` 包（约 73 类，`WB`/`WBText`）** |
| Application | `KillerApplication193` 等变体 | 同为 `KillerApplication193`（**不能靠它区分**） |
| native 面 | 单入口 `Changes(Context,int,String,int,boolean,String)` | `Java_bin_wb_WB_{cheatNative,cheatValue,statNative}` + `Java_bin_wb_WBText_{wbAllBytes,wbSync,wbKeyPart}` |
| 菜单形态 | WebView / prefs 开关 | **dex 自绘悬浮窗**（WindowManager），状态在内存 `ON[16]/VALUES[16]`，无 SharedPreferences |
| 配置 | `shell_config.xml` / 远程 HTML | **`WBTCFG01` 二进制容器**（文案表，加密） |
| 免责声明 | 邮箱 `bg888@188.com` | `assets/声明.txt`（纯文本） |
| 抓点路径 | memdiff 差分 BSS 旗标 → RVA 表 | 见本文件 §2–§4 |

判据优先级：**看 `libwbmod.so` 与 `bin/wb`** 两条，其余只作旁证。

## 1. 30 秒确认

```bash
unzip -l pkg.apk | grep -E 'classes[0-9]*\.dex|libwbmod'
unzip -o -q pkg.apk 'classes*.dex' -d /tmp/d && for f in /tmp/d/*.dex; do strings -a "$f" | grep -c 'bin/wb' ; done
strings -a libwbmod.so | grep -m3 -E 'wbmod|WBText'
```

## 2. 功能清单（不解密就能拿数量）

`bin/wb/WB.smali` 的 `<clinit>` 里：
- `ACTIONS`（String[]）长度 = **菜单项数**
- `ACTION_KIND`/`ACTION_MAX` 决定控件类型（0=开关、非 0=数值）
- `GROUPS` = 分组名列表
- 每项文案 = `WBText.get(index)`；`WBText.get(i)` 只是 `new String(wbAllBytes()[i], "UTF-8")`，**dex 侧没有解密算法**

⚠️ 只见 1 项不等于"单功能版"：`ON[16]/VALUES[16]` 预分配 16 槽、`dispatchValue` 带 `i==2` 特判 ⇒ 目录可能被裁过，原始构建约 15 项。

## 3. 文案解密（WBTCFG01 v2）

### 3.1 定位容器
- 优先在 `libwbmod.so` 文件态搜 ASCII `WBTCFG01`；找不到就运行期 dump `.bss`（可执行子模块所在段）再搜同一个 magic。
- 容器头（实测字段顺序，偏移相对容器 base）：

```
+0x00 magic "WBTCFG01" (8B)
+0x08 ver=2 | +0x0C flags=0x10000 | +0x10 kdf_variants=3 | +0x14 active=1
+0x18 module[24]            // "libwbmod.so" + 8B 保留
+0x30 reserved[16]          // 全 0
+0x40 keyblob_a[16] | +0x50 keyblob_b[16] | +0x60 perm[16]   // perm 是 0..15 的乱序
+0x70 tag | +0x74 key32 | +0x78 count | +0x7C total
                            // 幻想九霄 v1.0.212：131 / 9060
                            // 嘟嘟脸恶作剧 1.7.0：94 / 6377
+0x0080: 辅助记录区（指向 so 区间，与文案无关）
+0x1480: u32 tab[count+1]   // 变长偏移表
+0x2480: u32 0
+0x2484: global_iv[16]
+0x2494: 记录区（total 字节）
```

### 3.2 解密步骤
一键入口：`python3 04_scripts/_common/decode_wbtcfg.py <libwbmod.so|bss_dump>`（标准库实现，已在幻想九霄 1.0.212 与嘟嘟脸恶作剧 1.7.0 实测）。

1. `key16[i] = keyblob_a[i] ^ keyblob_b[perm[i]] ^ ((i*29 + 7) & 0xff)`
2. `d_enc = SHA256(global_iv16 ‖ key16 ‖ "WBText/enc/v2")`（标准 SHA-256，hashlib 直接可用）
3. 每条记录：`iv16@0x00 | payload@0x10 | tail32(HMAC)`，`payload_len = record_len − 48`
4. 密钥流：`ks(block) = SHA256(d_enc ‖ record_iv16 ‖ be32(block))`，**block 从 0 开始、每条记录重置**（不是 recordIndex）；按 32B 分块与 payload 异或
5. 尾 32B 是 HMAC-SHA256，salt `"WBText/mac/v2"`，消息 `be32(i) ‖ iv16 ‖ 密文payload`（可跳过校验，不影响取明文）

### 3.3 校验点（实测，便于下次自检）
- 幻想九霄 v1.0.212：`count=131 / total=9060`；索引 `51=无敌`、`52=战斗`；容器在运行期 dump 的 `.bss` 段偏移 `0x5a0c0` 处。
- 嘟嘟脸恶作剧 1.7.0：`count=94 / total=6377`；索引 `51=百倍伤害`、`52=战斗加速`、`53=无敌`；容器在 `libwbmod.so` 文件偏移 `0x390C0`（section `.wbtext_cfg`）。

## 4. 逻辑抓点

### 4.0 先判有没有热更

- **有 HotFix.dll（YooAsset bundle）** ⇒ 走 §4.1，改 IL。
- **纯 IL2CPP（无 HybridCLR / 无热更程序集）** ⇒ 壳自己带 Dobby，别去扫 il2cpp：`libwbmod.so` 的 `.data.rel.ro` 有 `wb_hook_items` 表（每项 32B：描述符指针 / replacement / orig 槽 / 辅助），描述符依次是 `类.方法`、命名空间、类名、方法名、签名长度、签名串。描述符第 4 个 qword 常是 RVA 缓存，与 so 内签名唯一命中点一致，可直接当锚点。运行时 `.bss` 里 `g_god/g_dmg/g_spd` 就是三个开关值。
  实例：嘟嘟脸恶作剧 1.7.0（`Unit.TakeDamage` + `Time.get_deltaTime`，详见 `10_docs/嘟嘟脸恶作剧/斌哥改包抓点.md`）。

**B站/TSS 加密包的额外一步**：原版磁盘 `libil2cpp`/`libunity`/`global-metadata` 可能被 TSS（`com.ace.gshell` + `libtprt.so` + `__tp*`）加密（metadata 头不是 `af 1b b1 fa`）。运行时解密后的执行段才是真实代码；可比对同版本斌哥包的明文件，通常只差 TSS 打在 `il2cpp_init` 上的 12B `adrp/add/br` 跳桩。移植时换明文 so/metadata，并删 ACE Application/服务/`libtprt`/`__tp*`（斌哥做法）。

### 4.1 跟壳不如直接打热更

新版壳 = 装载器 + 运行期解密的子模块（`JNI_OnLoad` → 子模块装载器 → 二代 JNI_OnLoad，子模块落 `.bss` 可执行段）。跟壳成本高，优先：

1. **取热更 DLL**：YooAsset bundle（`files/<16hex>.dat`）头是"假 PNG + 假 UnityFS 诱饵"；取**最后一个** `UnityFS\0`（版本∈{6,7,8}、后面跟 `5.`）砍掉前缀即为合法 bundle，UnityPy 直接读 → TextAsset `HotFix.dll`。
2. **IL 分析**：`ilspycmd -il` 出全量 IL，按"字段写点"穷举（本例 `HealthComponent.currentHealth` 共 19 处写点，唯一减玩家血的只有 `AttackSystemLogic.EnemyAttackHit`）。
3. **改法与限制**：改 IL 字节只在方法**首次执行前**有效（HybridCLR 首执行会把 IL 变换成内码缓存到 `imi+0x58`）；战中开关无效。

### 4.2 新版壳的两个反例（别重复踩）
- 入口扫描器（"找特征串 → adrp/add → BL 回溯 → 投票"）在你以为的"解释器入口"上**命中的是栈帧簿记函数**，不是解释器。
- 名字过滤用 **8 字节前缀 + 2 参 strcmp** 对裸名必然不等（`AttackSy` vs `AttackSystem`）；要用**全名**。

## 5. 下次的快速路径（照着走）

1. `unzip -l` 看 `libwbmod.so` + `bin/wb` ⇒ 判定新版
2. baksmali 读 `WB.<clinit>` 的 `ACTIONS/GROUPS` ⇒ 功能项数与文案索引
3. 搜 `WBTCFG01`（文件态优先，否则 dump `.bss`）⇒ `decode_wbtcfg.py` 全量解文案 ⇒ 得到功能名
4. 判有无热更：有 `<hash>.dat` 里的 `HotFix.dll` ⇒ IL 穷举字段写点；纯 IL2CPP ⇒ 直接读 `wb_hook_items` 表（§4.0）
5. 改 IL 时记住"首执行前才有效"；走 Dobby 挂点则用运行时 12B 跳桩复核

## 6. WBQuartz 变体（运行期解密子模块型）

**识别**：`libwbmod.so` 约 3.2 MB（不同包略有出入）、文件态无 `WBTCFG01`；`classes*.dex` 有 `bin/wb/*`；Java `WBText.get→native wbAllBytes()`，`WB` 的 native 方法含 `cheatNative(I)` / `cheatValue(II)` / `nativeApiCall(ILjava/lang/String;)` / `statNative()`。与 §0–§5 的旧 WB（文件态 `WBTCFG01` / `wb_hook_items`）不同。具体游戏的包名、版本、RVA、偏移、槽位与抓点表只记在 `10_docs/{游戏}/`；本技能只保留可复用的方法与判据。

**抓法（可复用；偏移和数量每包现场读取，不跨游戏套用）**
1. 读 `/proc/<pid>/maps`：libwbmod 周边会出现 r--p 匿名段（子模块 rodata/text/PLT）与 rw-p（data/bss），段大小在不同游戏可能相同或不同；`toybox dd if=/proc/<pid>/mem ... iflag=skip_bytes,count_bytes` 按十进制地址整段 dump（root；`/system/bin/dd` 是 toolbox，不支持 iflag）。Windows 下大段二进制先写设备 `/data/local/tmp/` 再 `adb pull`，不要经 PowerShell/adb exec-out 文本管道，否则 LF 可能被转成 CRLF 使字节数增加。
2. 在匿名 rw 段搜 `WBTCFG01` → `04_scripts/_common/decode_wbtcfg.py <dump> --offset <off>`；只解出 UI 文案，功能列表在别处。
3. 功能列表优先 Java `WBModals.STATE.features`（ServerFeature: id/name/intro/slotId/uiKind/minVal/maxVal/defVal/curOn/curVal/active/vaultDecrypted…）；未登录时 `active=false, slotId=0, uiKind=-1`。也可从 native rw 段的 feature 记录读（结构与偏移按现场 dump 定位，不要写死固定 stride/偏移）。
4. 字符串解密函数常见形态：`bl <decrypt>` 前 `adrp+add x0`=密文、`mov w1`=len、`mov w2`+`movk w2,lsl#16`=seed；算法 `state=seed; for i,b: state=state*0x19660d+0x3c6ef35f; plain[i]=b^((i*0x5d)&0xff)^(state>>16)`。新版可能解出的是 hex 序言签名而不是内部名，按调用点上下文判断。
5. 状态读取：子模块里一般有 `get_value(slot)` 与 `is_enabled(slot)` 两个小函数（从 handler 调用点反推地址），slot 范围可能 1..30；状态表指针在 rw 段全局。状态表是编码/带校验结构，不能当明文直接读。
6. **先让用户登录并开启功能，再抓**：未登录/未开启时 hook 可能未安装，`cheatNative` 可能返回负值且 ctx orig 槽全 0；别据此判断“雷电无法装钩”。登录开启后 dump 游戏库 RX 内存与磁盘逐字节 diff → 12B 内联桩（通常 `adrp x17; add x17,x17,#imm; br x17`）→ 解出匿名 text 区 handler。再在匿名 text 中搜引用该 handler 地址的 `adrp+add` 定位注册代码 → 安装调用 `(x0=target, x1=handler, x2=&ctx.orig)`；target 可用原函数序言签名匹配回磁盘 RVA（序言签名常以 ASCII hex 存在 ctx，或用 rodata 解密）。ctx orig 槽指向 heap trampoline（复制原前 12B + `ldr x17,literal; br x17` 回 site+12），可作回跳校验。
7. 辅助：frida 17 默认无内置 Java bridge；可用 `01_tools/phantom-frida/src/node_modules/frida-java-bridge` 经 `frida.Compiler` 打包 agent（入口 `import Java from 'frida-java-bridge'`），做法见 `04_scripts/敢达争锋对决/gdzfdj_javabridge_set.py`；也可用 frida 16.x 的 server+Python。
8. **坑**：Dobby 对以 `bl` 开头的目标函数，trampoline 可能把该 `bl` 重定位为 `ldr x17,literal; blr x17` 再跳回 `site+12`，因此“前 12B 逐字节等于磁盘”不能作为唯一通过条件；按实际反汇编核对 literal。匿名段基址、handler 偏移、ctx 布局、hook 数量随包/版本变化，全部以该游戏文档和现场 dump 为准。

## 7. WBQuartz + Lua 注入型（2026-12-20 实测，跨游戏判据）

**适用判据**：游戏是 Cocos2d-x + Lua，WBQuartz 的 `nativeRender` handler 同时读取全部菜单槽位，并把槽值格式化进一段脚本字符串；解密后出现 `_G.__wb_st`、`__wb_sync_*`、`lua`/`Lua` 调用链。此时四项功能的真实修改点通常不在 native handler 本体，继续只反汇编原生桩会把同步器误当玩法实现。

1. **先确认菜单槽位与原生同步器**：运行期读 `ServerFeature`/`ON`/`VALUES`，再对 `libgame.so` 做内存-磁盘 diff。`nativeRender` 的 handler 若逐个读 slot1..N、钳制数值并把槽值作为整数参数传入一段字符串，优先检查它调用前的字符串解密结果。
2. **识别 Lua 执行桥**：解密模板若形如 `_G.__wb_st={d=%d,...}; ... __wb_sync_*`，顺 handler 的调用目标看通用 `run_lua(ctx, state, script, out)` 小函数。其内部通常按顺序调用一组来自 `ctx` 的 Lua API 回调（加载 buffer → pcall → 读栈结果 → 恢复栈），并在成功/失败时恢复栈顶。无需先拿到 Lua 符号名：调用序列和脚本成功后的标志变化即可确认桥。
3. **从 ctx 直接取待安装脚本**：`nativeRender` handler 除 `__wb_st` 同步模板外，还会从 `ctx+偏移` 取若干 NUL 结尾的 Lua 字符串，在门控位满足且完成位为 0 时逐段执行；脚本返回 1 才置完成位。dump ctx 头部，找连续字符串指针；逐指针读进程内存到首个 `\0` 即得原文。**脚本原文与成功标志是抓点证据**，不要只留反汇编伪代码。
4. **读清状态映射**：反汇编同步 handler，确认 `__wb_st` 各字段如何由 slot 得出（滑条钳制、开关布尔化）以及周期/状态变化触发条件。随后在 Lua 原文中找对应字段的消费点；通常同一段脚本会先中和反作弊/校验类，再包装真正的游戏方法，必须把“保护绕过”和“玩法修改”分开记录。
5. **确认安装而非仅提取**：脚本可能依赖战斗场景才加载的类，初次读取可能 `return 0`。看每个脚本的门控位与完成位；四段均完成后，Lua 原文中的类/方法名才是可落地的修改点。必要时只请用户进入对应场景，不自动化玩法验收。
6. **第二阶段的实现对象**：记录的是游戏 Lua 类、方法、字段与状态语义（例如血量/金币/射程入口），不是 WB 的 ctx 偏移或匿名 VA。新菜单应实现等价 Lua 修改与自身桥接；不要把 WB 壳/服务器当依赖。

**实例**：保卫萝卜4 1.4.1 的四段脚本、`nativeRender` 同步器与原生保护桩见 `10_docs/保卫萝卜4/保卫萝卜4_1.4.1_斌哥抓点.md`；本技能不保存游戏私有偏移。

## 8. WBQuartz 2.0（BWP2 签名块 cargo 型，2026-12-21 实测）

**识别**：APK `lib/` 内**没有** `libwbmod.so`；dex 同时出现 `bin/wb/*` 与 `com/bw/lsxy/*`（`Boot`/`Cargo`/`PayloadLoader`/`SdkTpBoot`）；APK Signing Block 自定义 ID 对里是 `BWP2` 容器：常见 `1ZWB`（含 `classes.dex` 小 stub、`libwbmod.so`、`wb_logo.png`）与 `DSWB`（含 `sdk_classes.dex`、`arm64/libtoolchecker.so`、`arm64/libmsy-sdk.so`、`sdk_bridge.dex`）。`libwbmod.so` 文件态无 `WBTCFG01`（运行期解密子模块到匿名段）。

**入口链**：`GameApplication.onCreate → com.bw.lsxy.SdkTpBoot.install(app)`；`GameActivity.onCreate → Cargo.bootstrap + bin.wb.WB.tpStart + Cargo.afterBg`。`Boot` 读自身 APK 的签名块扫 BWP2、把 `libwbmod.so` 等解到 `code_cache/bw/`，`PayloadLoader.load("wbmod")` 加载；`WB.tpStart(context)` 内对 Activity 调 `WB.init(activity)`。

**BWP2 解析（脚本化即可，不依赖`.so`）**：`magic "BWP2" + u32 ver`；随后连续 entry：`u32 nameLen | name | u32 flag | u64 compLen | u64 rawLen | data`（`compLen==rawLen` 为 stored，否则 raw deflate `-15`）；到文件尾结束。

**雷电/模拟器启动闪退绕过**：Android 14 x86_64+houdini 上，斌哥包常在 `libmsaoaidsec.so`（OAID SDK，线程名 `wpsdk-ad-req-*`）经 houdini 触发 SIGSEGV（fault≈0x4，backtrace 全在 `libhoudini`）。root 下把已解压 `/data/app/.../lib/arm64/libmsaoaidsec.so` 备份后替换为只导出 `JNI_OnLoad`（返回 `JNI_VERSION_1_6`、不注册 native）的 arm64 stub（`chown system:system`、`chmod 755`、`chcon u:object_r:apk_data_file:s0`），游戏可继续到主界面（OAID 抛 `UnsatisfiedLinkError` 被 SDK 吞掉，不崩）。无 root 真机通常不需要此步。

**抓点要点**
1. 菜单为**账号云控**：未登录时 `WBModals.STATE.features` 为 `active=false/slotId=0/uiKind=-1/vaultDecrypted=false`，`WB.nativeApiCall(1, ...)` 返回 `logged_in:false`，`cheatNative(slot)` 返回负值（如 -3）。登录宝盒账号后 `active=true`、`slotId/uiKind/minVal/maxVal/defVal` 才有效，`vaultDecrypted=true`。`WB.statNative()` 返回 `s<slot>:<on>:<value>|...` 可直接核对；`WB.cheatNative(slot)` 会切换并返回该槽新值（关时 0，开关开时 1，滑条开时为值/max）。
2. 比对对象是**运行时实际加载的游戏库**：`/proc/<pid>/maps` 显示路径可能是 `data/data/<pkg>/app_libs/.../libX.so`（启动时从热更/下载目录复制），与 APK 内 `lib/` 同名文件**不是同一份**（大小/md5 可能不同）。先按 maps 路径把磁盘文件拉出来，再对文本段逐字节 diff。
3. 功能开启后，游戏库文本段出现 N×12B 的 Dobby 内联桩（`adrp x17; add x17,x17,#imm; br x17`），跳向 libwbmod 匿名子模块的 handler；**关闭功能不会卸桩**（hook 常驻，handler 运行时查槽状态表决定是否生效），所以不能用 `cheatNative` 开关反推归属。
4. 归属方法：解每个 handler 前 ~0x800 字节，找槽判定 helper（读 native 槽状态表、按 `slot*0x28` 取记录的小函数）调用前的 `mov w0,#slot`；同一 handler 可能出现多个槽（多槽复用）。不调用槽 helper 的 handler 多为共享包装（读对象字段+调原函数+记统计），标 COMMON，不硬塞进功能。
5. 槽状态表在 rw 段全局指针指向的堆里，记录是 XOR/校验编码（handler 内 `eor`+常数校验后解码），不要当明文直接读；以 Java `statNative`/`cheatNative` 返回为准。
6. 菜单文案用 `frida-java-bridge` 调 `WBText.get(i)` 全量取（本次 420 槽内 ~418 条非空）；`nativeApiCall(1/2)` 可拿 bootstrap JSON 看自带的 game_name/terms/routes/features 字段。


### 8.1 HybridCLR/IL2CPP 名字分发 + Java bridge 变体（2026-12-23 实测）

- **App 主库是 libil2cpp + HybridCLR 时，不能按“功能数 = 桩数”判断漏抓**：实测可以只有极少数 12B Dobby 桩（都在 `libil2cpp.so`），其中一个 handler 同时读多个功能槽，再按类名/方法名分发改写 `x2` 参数缓冲；另一个反而是不读槽的 COMMON 包装。先看 handler 有没有调槽判定 helper，再下结论。
- **名字分发型 handler 的通用形态**：`x0=frame/stack`、`x1=MethodInfo*`、`x2=参数缓冲 a3`（`[0]=this`，`a3[2]=arg1(+8)`、`a3[4]=arg2(+16)`、`((_DWORD*)a3)[6]=arg3(+24)`）；`x1` 经两个访问器分别取**类名**与**方法名**；WB 上下文（全局指针）里是 66 字节名字槽（`name[0..63] + first_char + len`，槽偏移 `slot*0x42`），handler 做“类名+方法名”匹配后只改 `a3` 参数，再尾调原函数指针。侧别/阵营通常由字段名解析器取目标对象的某个字段判断（字段名只在各游戏文档记录）。
- **IDA 反编译匿名子模块**：把 `/proc/<pid>/mem` dump 的匿名段按 VA 包成最小 AArch64 ELF（一个 `PT_LOAD`，`p_vaddr=运行时地址`，`p_offset=0x1000`），`idat.exe -A -S<script>` 设入口后 `ida_hexrays.decompile(ea)`；即可把大函数 handler 变成可读伪代码。先反编译槽判定/字段解析 helper，再把 handler 里的字符串比较映射回 66B 名字槽即可得到功能-字段-公式表。
- **Frida Java bridge 的类加载器坑**：`bin.wb.*` 不在 base.apk，而在 BWP2 `1ZWB.classes.dex` 被解到 `code_cache/bw/` 后由 DexClassLoader 加载；`Java.use("bin.wb.WBText")` 默认 Loader 会 `ClassNotFoundException`。先 `Java.enumerateClassLoadersSync()`，对每个 loader 试 `Java.ClassFactory.get(loader).use("bin.wb.WBText")`，命中后再用它取 `WBText.get(0..999)`、`WBModals.STATE.features`、`WB.getNativeStatSummary()`/`WB.statNative()`。
- **WBTCFG01 的 flags 变体**：运行期容器 header 为 `ver=2, flags=0x20000, kdf_variants=3` 这一类变体时，`decode_wbtcfg.py` 可能解出乱码；此时不要继续猜 KDF，直接用 Java `WBText.get(i)` 全量取非空文案即可（容器位置/字节/条数仍记入游戏文档）。
- **BWP2 解析起手**：`04_scripts/蓝色星原/lsxyly_sigblock.py list <apk>` 看自定义 ID；`extract --id 1ZWB/DSWB` 后按 `magic "BWP2" + u32 ver` + 连续 entry (`nameLen/name/flag/compLen/rawLen/data`，stored/deflate -15) 解出 `libwbmod.so` 与 `classes.dex`。

> 单游戏的包名、版本、RVA、handler 地址与槽位表只记在 `10_docs/{游戏}/`（先例：`10_docs/异环/异环_1.6.0_斌哥抓点.md`），本技能不保存游戏私有数值。

### 8.2 WBQuartz + Unity IL2CPP/HybridCLR：4B 公共解释入口钩（2026-12-24 实测）

- **先判形态**：`libil2cpp.so` 内含 `HybridCLR`/`InterpMethodInfo`/`AllocStackSlot`/`AllocFrame` 等串，AOT `global-metadata.dat` dump 看不到热更玩法类；`libwbmod.so` 仍为 3.2MB 级、文件态无 `WBTCFG01`，运行期解密到匿名段。
- **不要只找 12B Dobby 桩**：该形态可只在 `libil2cpp.so` 的文件映射文本段出现 **两处 4 字节相对 `B`**（不是每功能一个桩）。把 libil2cpp 各可读映射按 file offset 对回 APK 原 so，过滤 rw/重定位噪声后看小 diff；Houdini 下代码页可显示 `r--p`，不要因无 `x` 权限跳过。两处分别落在公共调用入口和元数据/栈帧辅助入口，分支目标都在 libwbmod 匿名代码；其余应用原生库文本映射应与磁盘一致。
- **4B 补丁验证**：用 capstone 按实际 RVA 解 `B` 的 PC 相对目标；被覆盖的首条指令（如 `stp ...`）通常保存在匿名 trampoline：`原首指令 + ldr x17, #literal; br x17`，literal 回 `site+4`。WB 全局保存的 `off_...` 可能是指向“指针槽”的指针，需再解引用一次才得到 trampoline 入口。
- **一个分发器覆盖多项**：主 handler 收 `a2=MethodInfo*`、`a3=args` 数组（`[0]=this`，其后为显式参数）；用 IL2CPP API 取类名/方法名后按名称分派，直接改 `args[n]` 或经 `il2cpp_runtime_invoke` 调当前对象方法，再尾调 trampoline。`WB` 的 rw 上下文含 66B 描述符（`name[0..63] + tag + len`）及交错的整数配置（倍率上限、buff 表、缓存对象/方法指针）；先从 Java bootstrap JSON 与 `WB.statNative()` 取槽位/当前值，再从上下文 heap 取类/方法/字段名与常量，逐分支对应功能，不要按功能数硬猜 hook 数。
- **反编译对齐坑**：把多段匿名 dump 拼最小 AArch64 ELF 时，`p_offset=0x1000` 必须让文件字节真正从 0x1000 起；ELF64 header(64B)+单个 program header(56B)=120B，不是 128B。拼完先用已知 VA 的原始字节回验；错 8B 仍可能反出貌似合理的指令，但地址和寄存器会整体错位。
- **过检对照**：该形态下实际过检可只是 Java 层 `PackageInfo.CREATOR` 签名伪造（ApkSignatureKillerEx 注入继承链，进程内 `getPackageInfo(...,64).signatures[0]` 返回内嵌官方证书哈希，而 APK 真实签名是改包者证书）；先实测 creator 类与包内/系统签名哈希，再判断是否存在 dex 校验。未找到 dex 校验专用 hook 时不要把“未发现”写成“绝对不存在”。

### 8.3 WBQuartz + Unity IL2CPP 全量 Dobby 桩枚举与双 helper（2026-12-26 实测）

- **枚举桩以内存三指令为准，别用「12 字节整段 diff」筛**：同页若另有 TSS 运行时解密差异，Dobby 桩会被并入更大的 diff 段而漏计（实例：火力苏打 1.42.2327580 直接扫内存 `adrp x17 / add x17,x17,#imm / br x17` 得 23 个桩，按 12B diff 只得到 16 个）。做法：对 libil2cpp 文本段内存逐字找 `br x17`(0xD61F0220)，回看前两条是否为 adrp x17（`(w & 0x9F00001F)==0x90000011`）与 add x17,x17,#imm（`(w & 0xFFC003FF)==0x91000231`）；再用 adrp/add 算目标 VA。diff 只作旁证。
- 个别桩的目标可能不在 libwbmod 匿名段（落到当前 maps 里没有映射的近跳板地址，读 /proc/pid/mem 报 I/O error）→ 单独记未决，不要硬把它算进已确认 handler。
- 有的变体有**两个槽判定 helper**：`get_value(slot)`（带校验解码，无效/未启用返回 0）与 `is_enabled(slot)`（读 slot 记录某字段非零）；handler 常成对调用（先 get_value 比较值域、再 is_enabled 门控）。归类时两者 `bl` 前的 `mov w0,#N` 都要统计。还有一类 handler 本体很小、先懒初始化 ctx 再 `ldr x0,[ctx+off]` 尾调共享体（多个桩共用一个 body）→ 要跟尾调用追到共享体再数槽。
- 先例：`10_docs/火力苏打/火力苏打_1.42.2327580_斌哥抓点.md`。

## 9. WBQuartz + Unreal Engine（libUnreal.so 文本段，2026-12-23 实测）

**判据**：`lib/arm64-v8a/libwbmod.so`（约 3.2MB，文件态无 WBTCFG01）+ `classes5.dex` 含 `bin.wb.*`（`WB`/`WBBridge`/`WBModals`/`WBText`）+ `libUnreal.so` 数百 MB（无 libil2cpp/global-metadata）；APK Signing Block 仅 v2/v3 + `werB`，无 BWP2 cargo；`classes4.dex` 可能是 ApkSignatureKillerEx，`classes6.dex` 是 WB SDK/shell（`pMKtzITDocBsjvX`/`SignatureSpoof` 等）。不要与 IL2CPP 名字分发混写。

**抓法**

1. root dump 进程 `libUnreal.so` 的全部文件映射（r--p/rw-p；houdini 下 arm64 代码页可能显示 `r--p` 而非 `r-xp`，不代表没加载）。对文本段（文件偏移到 `.data.rel.ro` 之前）做内存 vs APK 文件 diff，只取 12B 整段差异；`.data.rel.ro` 起是重定位差异，别当桩。每个 12B 补丁按 `adrp x17 / add x17,x17,#imm / br x17` 解到 handler VA；用 `.eh_frame` FDE 可核对站点是否都在函数入口。
2. handler 位于 libwbmod 的匿名 r--p 解密子模块（不是文件映射），dump 时要把 libwbmod 周边匿名段一起取。再扫其它已加载库的文件映射 diff，确认没有漏掉的 Dobby 桩。
3. 定位 ctx：handler 会从匿名数据全局指针 `ldar` 一个 heap 结构（同一形态下所有 handler 共用）。按 `/proc/<pid>/mem` 读该指针前 0x200~0x300 B，可读到目标函数地址表、原函数 trampoline 指针、状态/配置字段（倍率上限、字段偏移、缓存玩家对象等）。目标地址表项数应与 diff 得到的桩数一一对应。
4. 槽位读取：匿名段里通常有 `get_value(slot)` 小函数（`mov w0,#slot; bl get_value`），返回 int；槽状态表是带校验的编码记录，不是明文。handler 里 `mov w0,#N` 后调用它即可得槽位号；`WB.statNative()` 的 `sN:on:value|...` 可作为运行态交叉验证。
5. 本地玩家/目标判定：handler 通常经 ctx 的函数指针调用引擎 helper（弱指针解析、对象 owner 解析、布尔属性读取），并把本地玩家对象缓存在 ctx 固定字段；先反编译这些 helper 与 handler 内的 ctx 偏移，再写语义。不同 handler 会分别读直接对象、owner/父链或缓存对象。
6. UE handler 常有 `str d8,[sp,#-0x40]!` 这类 SIMD 预索引保存；IDA 9.3 Hex-Rays 可能报 `positive sp` 并给出错误输出。把匿名段做成最小 ELF 的分析副本，把该指令换成 `sub sp,sp,#N`、对应 epilogue `ldr d8,[sp],#N` 换成 `add sp,sp,#N`（只改分析副本，原 dump 不改），即可正常反编译；纯 capstone 反汇编可作交叉校验。
7. 签名/过检测：这种变体常见 `classes4.dex` = `bin.mt.signature.KillerApplication193`（ApkSignatureKillerEx），`GameApplication` 改继承它并在 `onCreate` 注入 `WB.attach`；其 `killPM(pkg, base64证书)` 让 app 内 PackageManager 返回伪造证书。可用 Frida 对比 app 内 `getPackageInfo(GET_SIGNATURES)` 与系统 `dumpsys package` 的签名验证是否生效。其它 SDK 检测（root/emulator）是否被改，必须等原版到位做差分，不能只看库存在就下结论。
### 8.4 WBQuartz + Unity IL2CPP 匿名子模块：Frida 读内存 + 堆描述符表（2026-12-31 实测）

- **雷电 Houdini 下 Frida 17 是 x86_64 进程**：`Process.enumerateModules()` 看不到 ARM64 模块，但 `ptr(ARM64_VA).readByteArray(n)` 可直接读真实内存（`/proc/<pid>/mem` 在 su 下读报 I/O error 时改用这个）；读匿名段/il2cpp 靠 `/proc/<pid>/maps` 的 VA 手工给。Java 侧用 `frida-java-bridge` 7.0.13 打包 agent 读 `WB.statNative()`、`WB.ON/VALUES`、`WBModals.STATE.features` 字段。
- **8 个桩与隐藏描述符表**：`libil2cpp` 内存两段逐字扫 `adrp x17 / add x17,x17,#imm / br x17`，命中数就是 WB 的 hook 表项数（本例 8）；每个桩按 adrp/add 解出的目标在 `wb_anon_r2` 匿名可执行段，是独立短 handler。WB 堆 ctx（全局指针 `ldar` 读得）在 +0xec8..+0xf00 存 8 个原函数 trampoline 指针（每条 28B 或 40B：原序言 12/24B + ldr x17/br x17 + 8B 字面量回跳桩+0xC；handler 结束时 `blr x8` 回去）。堆内描述符表 stride 408B（0x198）：ns@+0x00、class@+0x40、method@+0x80、argc@+0xc0、RVA@+0xc8、flags@+0xd0、签名hex串@+0xd8（按全表等距与逐条 RVA 核对，不跨版本套用）。8 项按槽位 1–6 串联：一个桩可同时判 1/2（DealDamage），同一功能也可挂 2–3 个方法（无限技能挂 DoUpdate+GetMP+ChangeMPBy）；首条描述符 method 字段曾为 PlayerObj 而 dump.cs 精确 RVA 为 DealDamage，方法名以精确声明为准并保留冲突。
- **槽位 helper**：`mov w0,#slot; bl 0x400020d77690` 返回解码后的槽值（0=关，滑条值即倍率）；对象匹配 helper 0x400020d70a30；`WB.statNative()` 给 active 计数，WB.ON/VALUES 数组给逐槽状态，两路交叉核对。
- **槽位语义串**：slider 值 >=2 才改（1 等同原版），上限用 `min(槽值, maxVal)` 钳制后再做 Fp 溢出安全乘；倍率参数写回栈副本/寄存器后回跳。DoUpdate 清 `CoolDownRemain(+0x40)`/`MuteRemain(+0x54)`，GetMP 对 order<=0xC 返回 Fp 9999（0x270f00000000），ChangeMPBy 只拦负 delta。全屏攻击 ActorHitActor 槽6：先调一次原函数，再遍历 BattleBase.Cur.PlayerObjMgr.ActorList（BattleBase+0x50 -> PlayerObjMgr+0x18），跳过 Faction==Player、IsDead、Attr==null、Attr.m_HP<1 的候选，对其余候选以 hitBox=0/behitBox=0 再次调用原 ActorHitActor；helper 内部字段名未完全反编译时保留 note。

## 10. WBQuartz + 自研 Lua 引擎：首次启用时抓临时 Lua 原文（2026-12-24 实测）

**适用判据**：`libwbmod.so` 无文件态 `WBTCFG01`，运行期匿名段解密；游戏主库不是 Unity/Cocos，而是自研 C++ 引擎并导出 `lua_*`/`tolua_*`；WB 子模块内含 `lua_gettop`/`luaL_loadbuffer`/`lua_pcall`/`lua_settop`/`lua_getfield`/`lua_pushcclosure`/`lua_pushnumber`/`lua_setfield` 函数指针表。

1. **先分清常驻与一次性。** 菜单状态可通过 Java bridge 读 `WBModals.STATE.features`、`WB.statNative()`；但按 slot 注入的 Lua 原文只在首次启用时由 WB 放入 ctx 的临时堆缓冲，scheduler 调 `luaL_loadbuffer`/`lua_pcall` 后立即清零。功能已 ON 后再挂 hook 或事后 dump 只能看到持久化后的 Lua 包装，拿不到注入原文。
2. **重启时机与用户动作。** 重启后 WB 原生状态常回全关/默认值，且可能重新要求条款；先布置抓取，再请用户手动同意条款并开启目标功能（功能验收仍由用户完成）。捕获窗口通常只有几十至几百毫秒，事件必须发生在 poller 运行期间。
3. **不要依赖 x86 Frida 拦 ARM64 原生代码。** 雷电 x86_64 + Houdini 下，x86_64 Frida 可用于 Java bridge/读内存，但 `Interceptor.attach` 常抓不到翻译执行的 ARM64 函数；应在主机 NDK 编一个 x86_64 Android 小工具，以 root 读 `/proc/<pid>/mem`，进程启动前就轮询（按 `/proc/*/cmdline` 找目标 pid）。
4. **定位瞬态字段。** 在匿名子模块里从 `luaL_loadbuffer` 调用点反查 scheduler：它按 slot 循环读取位图和“脚本指针+长度”数组，成功后清位并释放。先轮询全局 ctx 指针及位图；仅当位图非零时再读指针/长度并复制缓冲，能显著降低 syscall 噪声并抢在清零前落盘。字段偏移从当前子模块反推，不跨游戏/版本写死。
5. **取原文而非伪代码。** 捕获的 buffer 就是传给 `luaL_loadbuffer` 的 UTF-8 Lua 源码；核对每个 slot 的 SHA-256、功能对应关系和脚本内 `_wb_ok_N`/包装函数名。同时保留原生 12B 桩 diff，因为同一功能可能既有 native handler 又有 Lua 包装（两路都属抓点，不自行去重）。
6. **C 回调只是状态桥。** 常见 C closure（如 `_wb_q`）只把启用标志/滑条值钳制后压回 Lua 栈；它本身不改游戏。真正 hook 点在 Lua 源码里：`setHP`/`modifyHP`/`startCD`/`isCD`/`getCDProgress`/`getWeaponCD`/`syncMoveSpeed` 及 `LuaClient.update` 秒级刷新/补挂。记录条件、过滤函数、原函数回退和所有类表。

> 单游戏 slot 地址、ctx 偏移、脚本哈希与原文只记 `10_docs/{游戏}/`；技能只保留方法。

## 11. BWP2 v3/v4 + ACE/libtprt + metadata magic 清零 + 局部函数磁盘加密：非 ptrace 抓点流程（2027-01-01 实测）

**触发判据（命中多条即走本节）**：
- 签名块 BWP2 `1ZWB` 的 u32 version 为 3、`DSWB` 为 4（entry 格式仍是 `u32 nameLen | name | u32 flag | u64 compLen | u64 rawLen | data`，`compLen==rawLen` 为 stored，否则 raw deflate `-15`，可一路解析到 EOF 校验闭合）。
- 进程 maps 有 `libtprt.so`、logcat 有 `com.ace.gshell`（`:GP7Worker`/`:GP7Service`）；APK `classes*.dex` 出现 **ZIP CRC 不匹配**（标准 `zipfile.read` 抛 `BadZipFile: Bad CRC-32`，须按 local header 原始偏移 `header_offset + 30 + fn_len + ex_len` 取压缩流自行 inflate 绕过 CRC 抛错）。
- 运行时内存扫不到 `af1bb1fa`；磁盘 `global-metadata.dat` 头非标准魔数；部分目标函数在磁盘 `libil2cpp.so` 的前 12B 仍是密文（与 Dobby 蹦床原序言不同）。

**抓法（顺序执行，避免在壳和 dumper 上空耗）**：
1. **先非 ptrace 读，严禁对本类包 `Frida.attach`**：`dev.attach(pid)` 注入在这类 ACE 包上会直接让主进程与 `:pushcore` 同一秒退出（无新 tombstone，`attach` 报 `No such process`）。不要反复重试 attach；改用 NDK `clang --target=x86_64-linux-android35 -nostdlib -static -fno-pie -fno-stack-protector -fno-builtin -Os` 编纯 syscall freestanding 静态 x86_64 小工具，root `pread(/proc/<pid>/mem)` 按 maps VMA 精确区间读（失败按 4KB 页回退、坏页填 0 并计数）——不 ptrace、不写目标内存、不注入线程，实测多轮全内存扫描目标 PID 始终存活。
   - 传回主机用 `adb exec-out` + Python `subprocess.PIPE` 二进制收流（先拿已知 ELF 头 16B 做逐字节自检排除 CRLF/文本转换），不用 PowerShell `>` 重定向二进制，也不依赖 `adb push`/`adb pull` 多次往返（实测小文件 `adb push` 偶发挂起）。所有 `adb` 调用统一加 `subprocess.run(timeout=...)` 硬超时。
   - 多实例雷电确认 serial 用 `ro.serialno` + `ldconsole list2`（同机多个雷电实例 `android_id` 与 fingerprint 可能完全相同）；只操作授权 serial，禁止全机清理、重启或杀其他游戏进程。结束时只停自己启动的 frida-server、移除自己加的 `adb forward` 和自己创建的 `/data/local/tmp` 前缀文件，不动设备原有文件与他人会话进程。
2. **12B Dobby 桩只扫 canonical ARM64 映射**：Houdini 下进程里同一 `libil2cpp.so` 可能另有一组高地址副映射（映射 file offset 0 但不含 hook）；跳桩在 ARM64 PT_LOAD 对应的 canonical 映射上。用 `w3 == 0xd61f0220` 找 `br x17`，回看 `(w1 & 0x9f00001f) == 0x90000011`（`adrp x17`）与 `(w2 & 0xffc003ff) == 0x91000231`（`add x17,x17,#imm`）并按 adrp/add 位运算算目标 VA（注意符号扩展 21 位 `imm21`）。
   - `load_bias` 取 `p_offset==0` 的首个 PT_LOAD 映射起点减其 `p_vaddr`；用 ELF 段表把每个 canonical VMA 映射回文件偏移时按 `p_off + (rva - p_va)` 逐页换算（尾部小段 `va - off != 0` 且多段共享同一页 `map.offset`，直接用 `map.offset` 会写错位）。扫完 `libil2cpp` 再扫 `libunity.so` 排除漏桩；桩目标应落在 WB 运行期匿名代码段内。
3. **metadata 无 magic 时用段表结构定位**：在 `rw-p` VMA 按 4 字节对齐找 `u32[+4]` 合理版本号、且从 `+8` 起连续 ≥12 组 `(offset,size)` 满足首 offset 在 `0x80..0x4000`、offset 单调不减且段衔接单调、不越界（例如 `off+size < 64MB`），并要求汇总 header 算出的最大 `off+size` 落在合理大小且**与 APK 内 `global-metadata.dat` 文件大小精确相等**（或仅差页对齐零尾），VMA 页对齐且独立映射大小吻合。首 4B magic 在内存常被清成 `00000000`：原始导出文件保留原样（magic=0）作证据，另存一份只在主机副本把前 4B 改回 `af1bb1fa` 的诊断副本并如实记录改动。
4. **Il2CppDumper 因子版本布局报错时，走运行期 MethodInfo + MethodDef token 双锚定**：
   - 若 dumper 在 v24 系抛 `KeyNotFoundException (kIl2CppMetadataUsageInvalid)` 等布局异常且 `dump.cs` 未生成，不要伪造 `dump.cs` 或按最近声明行归因（JSON 如实标 `rva_declaration_exact=false` 并写明替代证据链）。
   - **用 token 公式认表最硬**：字符串池在 header `+0x18` 指向的段（明文 NUL 分隔）。在所有 header `(off,size)` 段里搜 `MethodDef` token 序列 `u32 == 0x06000001 + k`（先抽查前几十条再全验几千条，可放开 `size % stride == 0` 限制以防误判）：一次实测 MethodDef 步长 36、token 在 `+24`，`nameIndex@+0`、`declaringType@+4`、`parameterStart@+16`、`paramCount = u32@+32 >> 16`、`slot = u32@+32 & 0xffff`。参数表这类变体可能为步长 12 `{nameIndex@0, token@4, typeIndex@8}`，参数起始字段用「按该方法 `pcount` 取出的参数名序列是否符合该方法签名语义」自校准（一次实测在 `MethodDef+16`，且参数名如 `attacker/damageResult`、`cost/isCostOverloaded` 可直接证伪其他候选偏移）。`TypeDef` 步长/偏移用 `MethodDef.declaringType` 索引 + 已从运行期 `Il2CppClass` 读到的类名做 7/7 精确匹配校准（一次实测步长 88、`nameIndex@+0`、`namespaceIndex@+4`）。
   - **运行期方法记录快速定名**：全进程扫每个 `stub_va` 的 8 字节指针（`align=8`），找满足 **`[X] == [X+8] == stub_va`** 的记录：若 **`[X+0x18]` 指向 metadata 字符串池内的方法名起始**（前一字节为 NUL）、**`[X+0x20]` 指向 `Il2CppClass*`**（其 `+0x10`/`+0x18` 分别指向字符串池类名与命名空间起始），且 `[X+0x48]` 处 u32 是 `0x06xxxxxx` token，则该记录即目标方法记录。按 token 反查 `MethodDef` 并核对 `token == 0x06000001 + ri`、参数个数与 handler 透传寄存器约定（IL2CPP 常见 `(this, params..., MethodInfo*)`）吻合即闭合（字段偏移每次现场以字符串池验证，不跨版本硬套）。
   - **参数与返回类型名**：参数记录 `typeIndex` 常等于 `TypeDef` 某个固定 u32 槽（如 `+8`/`+20`）的值——对全表建 `u32值 → 集合(namespace.name)` 字典批量反查；只被一个类型名占有的槽才写确定类型名，一对多或查不到的保留 `typeIndex` hex、类型名标 `null` 列入 `pending`，并检查 handler 是否实际判断/使用该参数（纯透传参数类型未解析不影响 handler 语义）。
   - **字段名与数值偏移闭合**：读 `Il2CppClass` 字段数组（字段数组指针槽现场扫 `K+0..0x120` 自验，实测常见于 `K+0x80`；数组内条目步长与字段名指针偏移用「多条连续记录 `+0` 都指向合法标识符」确认，一次实测步长 32、`name` 在 `+0`、运行时 offset u32 在 `+24`）。**字段数组内 offset 并不单调**（混有静态/继承/乱序项），只能以「name 是否指向字符串池合法标识符」作为结束判据；按 offset 单调提前 break 会漏掉后半段字段，并在 `Il2CppClass` 前几个指针槽误撞到方法名数组提前停（应遍历候选数组直到 offset 列合理且在 `K+0x80` 等所有候选槽里选字段语义最吻合者）。
   - **值类型（struct）偏移换算**：`FieldInfo` 的运行时偏移对值类型含 `0x10` 装箱对象头，未装箱结构指针访问偏移 = `FieldInfo.offset - 0x10`（如 boxed `+0x18` 的 8 字节字段对应未装箱指针 `+0x8`），类实例偏移直接等于 `FieldInfo.offset`；值类型判据看 `TypeDef` flags（如 `Sealed` 等值类型属性位组合）及 `typeIndex` 在 `TypeDef` 槽位命中。字段宽度和类型用字段 `FieldInfo.type` 指针指向的 `Il2CppType` 字节互比确认。
5. **handler CFG、访存与 AOB 的三个新坑**：
   - **`blr xN` 必须顺序继续**（它是寄存器调用，原函数蹦床常通过 `ldr xN,[ctx+off]; blr xN` 调用后继续执行门控/恢复代码）；把 `blr` 当终止会把 handler 腰斩并制造假空洞。尾调原函数常用 `br xN`（`xN` 来自 `ctx` 蹦床槽），`br` 才终止当前路径并记为 `br` 尾调用。验收切片：每个 handler 从各自入口独立 CFG，做到 `gap_bytes == 0`、`size == insn_count*4`、各自区间互不重叠，再从各自桩独立 `adrp/add` 解 handler VA，禁止排序后按下标 zip。最后核验每个 handler 用到的 `ctx` 蹦床槽指针指向的蹦床，其 `ldr x17,#lit` 字面量（Capstone `op_str` 里已是绝对地址，不要重复加 PC）精确等于该桩 `stub_va + 12`，形成 `handler → ctx 槽偏移 → 蹦床 VA → 回跳字面量` 双向绑定。
   - 这类 WB handler 读游戏对象常封装 **`process_vm_readv` 自读**（`w0 = 0x10e` 即 ARM64 syscall 270，`x1 = pid, x2 = local_iov, x3 = 1, x4 = remote_iov, x5 = 1, x6 = 0` 调 variadic syscall 包装器，校验返回字节数 == 请求长度，指针 `& 0xffffffffffffff` 去高字节），返回负值且 `errno` 为 `ENOSYS(0x26)` 或 `EPERM(1)` 时回退另一个带 `0x72` 标记字节校验的读函数；写回常用直 `str`。反汇编要把「调 pid helper → 两段 iovec（`local_iov` 指向的接收缓冲地址）→ `mov w0,#0x10e` → 包装器 → `cmp x0,#size`」识别为一次字段读，追清 `local_iov.iov_base` 实际指向哪个栈偏移（别把帧指针 `x29` 偏移与 `sp` 偏移混算）。对临时改写类 hook 必须写清「原值存到哪个栈槽 → 调原函数 → 按 modified 标志从哪个栈槽恢复写回」，以及多槽复用时的分支先后与互斥（例如先分支改完跳到后分支入口，后分支首句检查前一分支条件不满足才执行）。
   - **磁盘局部函数仍加密的 AOB**：若目标函数磁盘前 12B 与蹦床保存的原序言不同，说明该函数磁盘态仍加密，禁止用磁盘前 12B 做 AOB。AOB 用蹦床里 `ldr x17` 之前的原序言前 12B（`adrp/adr/b/bl/b.cond/cbz/cbnz/tbz/tbnz/ldr literal` 的 PC 相对立即数按字节粒度置 `??` 通配）拼接运行期该函数 `+12` 之后未被桩覆盖的字节；先在「把全部桩前 12B 还原为蹦床原序言后的运行期代码镜像」里用 `bytes.find` 锚串+掩码验证唯一命中自身 RVA（不要纯 Python 逐 4 字节扫上百 MB），阶段 2 拿到官方原版后在官方 `libil2cpp.so` 再验一次。
6. **无 Java bridge 也能交叉验证槽号↔功能与当前值**：
   - WB 悬浮菜单为自绘窗口，但只读屏幕截图（`adb exec-out screencap -p` 由 Python 二进制落盘）可直接读功能标签、简介、滑条当前值/上限徽章、开关状态和顶部「N 项生效」；截图只佐证菜单契约，功能内部语义仍以 handler 证据为准。
   - 槽 helper 若为带 seqlock + SplitMix64 校验的编码状态表读取器，直接从反汇编读记录步长、`a/b/c/d` 偏移与返回值选择（注意 `csel` 前比较值若因下溢绕回 `UINT64_MAX` 会改变条件分支走向，不要只看 `csel` 字面猜），离线导出表内存复算出的候选值若与界面「开关=1、滑条=当前值」多重集完全吻合，再叠各 handler 内钳制上限常量与分支语义，即可在不开 Java bridge 的情况下闭合槽号↔功能配对（同时记录哪些槽为空记录 `a=d=0`）。
