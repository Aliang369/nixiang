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
- 容器头（实测字段顺序）：

```
magic "WBTCFG01" (8B)
ver=2 (u32) | flags=0x10000 | kdf_variants=3 | active=1
module[16]            // "libwbmod.so"
keyblob_a[16] | keyblob_b[16] | perm[16]   // perm 是 0..15 的乱序 + 尾字节 0x2a
tag=42 | key32=0xf470a35f
count (u32) | total (u32)                  // 实测 131 / 9060
+0x0080: 42 × 40B 辅助记录（指向 so 区间，与文案无关）
+0x1480: u32 tab[count+1]                  // 变长偏移表
+0x2480: total 字节密文
```

### 3.2 解密步骤
1. `key16[i] = keyblob_a[i] ^ keyblob_b[perm[i]] ^ ((i*29 + 7) & 0xff)`
2. `d_enc = H(global_iv16 ‖ key16 ‖ "WBText/enc/v2")`
3. 每条记录：`hdr20 | iv16@+0x14 | payload(len-0x30)@+0x24 | tail32(HMAC)`
4. 每条密钥流：`ks = H(d_enc ‖ rec_iv16 ‖ be32(recordIndex))`，按 32B 分块与 payload 异或
5. 尾 32B 是 HMAC-SHA256，salt `"WBText/mac/v2"`，消息 `be32(i) ‖ 密文payload`（可跳过校验，不影响取明文）

**关键坑**：这里的 `H` 是 **SHA-256 变体**（0x40 分组、0x80 填充、bit 长度），不要直接拿标准 hashlib 结果当对照；先用已知的一条（如索引 51/52）校准，再批量解。

### 3.3 校验点（v1.0.212 实测，便于下次自检）
`count=131 / total=9060`；索引 `51=无敌`、`52=战斗`；容器在运行期 dump 的 `.bss` 段偏移 `0x5a0c0` 处。

## 4. 逻辑抓点：别跟壳，直接打热更

新版壳 = 装载器 + 运行期解密的子模块（`JNI_OnLoad` → 子模块装载器 → 二代 JNI_OnLoad，子模块落 `.bss` 可执行段）。跟壳成本高，优先：

1. **取热更 DLL**：YooAsset bundle（`files/<16hex>.dat`）头是"假 PNG + 假 UnityFS 诱饵"；取**最后一个** `UnityFS\0`（版本∈{6,7,8}、后面跟 `5.`）砍掉前缀即为合法 bundle，UnityPy 直接读 → TextAsset `HotFix.dll`。
2. **IL 分析**：`ilspycmd -il` 出全量 IL，按"字段写点"穷举（本例 `HealthComponent.currentHealth` 共 19 处写点，唯一减玩家血的只有 `AttackSystemLogic.EnemyAttackHit`）。
3. **改法与限制**：改 IL 字节只在方法**首次执行前**有效（HybridCLR 首执行会把 IL 变换成内码缓存到 `imi+0x58`）；战中开关无效。

### 4.1 新版壳的两个反例（别重复踩）
- 入口扫描器（"找特征串 → adrp/add → BL 回溯 → 投票"）在你以为的"解释器入口"上**命中的是栈帧簿记函数**，不是解释器。
- 名字过滤用 **8 字节前缀 + 2 参 strcmp** 对裸名必然不等（`AttackSy` vs `AttackSystem`）；要用**全名**。

## 5. 下次的快速路径（照着走）

1. `unzip -l` 看 `libwbmod.so` + `bin/wb` ⇒ 判定新版
2. baksmali 读 `WB.<clinit>` 的 `ACTIONS/GROUPS` ⇒ 功能项数与文案索引
3. 搜 `WBTCFG01`（文件态优先，否则 dump `.bss`）⇒ 按 §3 解 131 条文案 ⇒ 得到功能名
4. 取 `<hash>.dat` 里的 `HotFix.dll` ⇒ IL 穷举字段写点 ⇒ 定位功能实现
5. 改 IL 时记住"首执行前才有效"
