# 斌哥「新版 WB 菜单」识别与快速抓点

> 适用：签名 `CN=binge2.keystore` + 菜单 dex 为 `bin.wb` + `libwbmod.so` 的改包（2026-11 起遇到的新形态）。
> 与旧版（`libSDKloading.so` + 单 native `Changes(...)`）**不是一套东西**，别按旧版路数找，也别把两者的证据混着写。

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

## 6. WBQuartz 变体（2026-12-20 保卫萝卜1 2.0.19 实测；新形态）

**识别**：`libwbmod.so` 约 3.2 MB、只导出 `JNI_OnLoad`、文件态无 `WBTCFG01`；`classes*.dex` 有 `bin/wb/*`；Java `WBText.get→native wbAllBytes()`，`WB` 的 native 方法含 `cheatNative(I)` / `cheatValue(II)` / `nativeApiCall(ILjava/lang/String;)` / `statNative()`。与 §0–§5 的旧 WB（文件态 `WBTCFG01` / `wb_hook_items`）不同。

**抓法（可复用）**
1. 读 `/proc/<pid>/maps`：libwbmod 周边出现 r--p 匿名段（.rodata/.text/PLT）与 rw-p（data）；`toybox dd if=/proc/<pid>/mem ... iflag=skip_bytes,count_bytes` 按十进制地址整段 dump（root；`/system/bin/dd` 是 toolbox，不支持 iflag）。
2. 在 rw 段搜 `WBTCFG01`（本次 anon_rw3+0x34c0，count=665/total=46256）→ `04_scripts/_common/decode_wbtcfg.py <dump> --offset 0x34c0`；只解出 UI 文案，功能列表在别处。
3. 功能列表：Java `WBModals.STATE.features`（ServerFeature: id/name/intro/slotId/uiKind/minVal/maxVal/defVal/curOn/curVal/active/vaultDecrypted…）；未登录时 `active=false, slotId=0, uiKind=-1`。native ctx 的 feature 记录在 rw 段（4 条 ×0x3f0：+4 id、+8 name、+0x88 desc）。
4. 内部名解密：子模块 .text 里 `bl <lookup>`（本次 0x400022969640）前 `adrp+add x0`=密文、`mov w1`=len、`mov w2`+`movk w2,lsl#16`=seed。算法：`state=seed; for i,b: state=state*0x19660d+0x3c6ef35f; plain[i]=b^((i*0x5d)&0xff)^(state>>16)`。本次 503 个名里前 17 个是游戏符号：libgame.so, dm_shared, is_boss, creep_clear, dm_rm_creep, add_money, add_mystone, get_mystone, pet_add, save_all, subhp, hurt, chk_money, get_money, render, in_range, chk_dex。**这些是 WB 内部标签，libgame.so dynstr 里没有，别当 ELF 符号去查。**
5. 7 个 hook 注册 `0x400022963270(descriptor, handler, &ctx.orig)`：subhp→0x…3770→ctx+0xe90；hurt→0x…3830→0xe98；chk_money→0x…3950→0xea8；get_money→0x…39f0→0xea0；render→0x…3ab0→0xeb0；in_range→0x…3c60→0xeb8；chk_dex→0x…3e30→0xec0（恒返回 0）。handler 里的 slot 检查 `0x4000229697f0(n)` 直接给 slot 号。ctx 配置字段（max_dmg / off_dmg=0x104 / off_money=0xb0 / off_range=0x324 / full_range=9999 / gold_cap=99999 / gem_add=50000 / pet_add=999 等）在 heap ctx+0xf10..0xf44。
6. **先让用户登录并开启功能，再抓**：未登录时 `cheatNative(1..4)` 返回 -3、ctx+e90..f08 全 0、libgame .text 与磁盘一致（此时 init 线程在 `/proc/self/maps` 找 libgame 的 `rwx` 映射；**别据此判断“雷电无法装钩”**）。用户登录并开启功能后，同一雷电环境实测已装钩：libgame 内存被拆成多段 r--p，r0 与磁盘逐字节 diff = **83 字节 / 7 处各 12B 内联桩**；ctx+e90..ec0 为 heap 上的 orig trampoline（复制原前 12B + `ldr x17,literal; br x17` 回 site+12，literal 可核对）。**装钩抓点 = dump libgame r0 与磁盘 diff → 解 `adrp x17,…; add x17,x17,#imm; br x17` → 目标即 §5 的 handler；ctx orig 槽回跳校验。** 本次 7 个 site（libgame RVA）：subhp 0x23aebc / hurt 0x2e4b20 / chk_money 0x227cd0 / get_money 0x227d90 / render 0x384a88 / in_range 0x2dda20 / chk_dex 0x2e7340。
7. 辅助：frida 17 默认无 Java bridge；要用 frida 16.x 的 server+Python（本次 16.7.19）才能 `Java.use('bin.wb.WBModals')` / 调 `WB.cheatNative`。

### 6.1 保卫萝卜3 6.4.1（com.feiyu.carrot3.m4399，WBQuartz 同构，10 hooks，2026-12-20 实测）

- 同构判据：`libwbmod.so` 3,201,528 B、文件态无 WBTCFG01、dex 的 `classes8.dex` 有 `bin.wb`；运行期匿名段大小同保卫萝卜1（ro 0x41000/text 0x83000/PLT 0xa000/rw 0x52000/bss 0x1cc000），但地址与段内偏移不同：本次 text 基址 `0x40002395f000`，rw3 基址 `0x4000239ef000`；WBTCFG01 在 `rw3+0x3f00`（count=670/total=46674）。**重开进程地址会变，只把 text 偏移与 libgame RVA 当锚点。**
- 功能记录：`rw3+0x3726c` 起 4 条 ×0x3f0（+0x04 id/+0x08 name/+0x88 desc）：134 百倍伤害、135 萝卜无敌、136 无限金币、137 全屏攻击。
- 本版 `text+0xa060` 解密出的主要是 **hex 序言签名**（48/24/30B），不是内部名；`text+0x31c0` 按签名在 libgame 中匹配目标，`text+0x3900` 安装 hook。ctx（0x13a8 B）内 `+0x72/+0x176/+0x27a/+0x37e/+0x68a/+0x78e/+0x10b2/+0x11b6` 等就是 ASCII hex 签名（另有 2 个签名来自 rodata 解密）。`install_hook` 共 10 次调用。
- 状态读取：`text+0xa210(slot)`=数值，`text+0xa180(slot)`=启用(bool)，slot 1..30；状态表指针 `*(rw3+0x357b8)`。
- 10 个 hook（handler text 偏移 → libgame RVA / ctx orig 槽）：`0x4230→0x864cc8/0x12c0`(slot1 百倍伤害)；`0x45f0→0xaaf2c0/0x12c8`、`0x4850→0xaaef58/0x12d0`、`0x4ab0→0xaafe18/0x12d8`(slot2 萝卜无敌)；`0x4b50→0xaadfe4/0x12e0`、`0x52d0→0x10ca674/0x12f0`(slot3 无限金币)；`0x5440→0xa68704/0x12e8`(slot4 全屏攻击)；`0x4170→0x760fa0/0x12f8`(slot1>1 或 slot2/3/4>0 则跳过，目标串「疑似作弊」)；`0x3d80→0xaf4a70/0x1300`、`0x3e60→0xaf49e0/0x1308`(无 slot 辅助，后者恒返 0x8000)。
- 语义要点：slot1 handler 把解码后的伤害值乘 slot1 值（2..100 才生效，乘积上限 1e8，值1不改）；slot2 三 hook 在启用时跳过萝卜 HP 原逻辑并触发 `ctx+0x1328`(引「怪物死亡」)清怪；slot3 的 `0x4b50` 走 `ctx+0x1318`(引「增加金币数」)加 50000，`0x52d0` 每 180 次把金币类资源抬到 9,999,999、宝石类 `stone_add_count` 抬到 sub+999999；slot4 在 orig 后强制返回 1。ctx helper：`+0x1320`=加密数值封装器；`+0x1348/0x1350/0x1358`=stone_add_count/sub 读取与写。
- **新坑**：Dobby 对 `bl` 开头的函数（本次 `0x10ca674`）的 trampoline 会把第 3 条指令重定位为 `ldr x17,lit; blr x17`（lit=0x400021891858）再 `ldr/br` 回 `site+12`，所以不能拿“前 12B 与磁盘逐字节相同”当唯一通过条件。完整表与复现命令见 `10_docs/保卫萝卜3/保卫萝卜3_6.4.1_斌哥抓点.md`。
