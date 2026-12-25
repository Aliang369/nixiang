# 老木改包菜单抓点

> 路径：`re-extract/laomu-mod-extract.md`
> 场景：已有一个可运行的老木改包菜单，需要从菜单功能反推实际游戏 Hook 点。
> 边界：只做授权范围内的只读分析和离线复现；不改设备进程内存，不把一次包的 RVA、base、状态槽当成跨版本常量。
>
> 静态优先：先走 [`laomu-static-capture.md`](laomu-static-capture.md)。本文用于静态缺口（菜单 HTML/加密载荷不在包内）的只读运行期补证、Hook 页反汇编与闭环验证；最终星光实现不依赖 LaoMu 运行时。

## 适用判据

先按候选指纹识别老木家族，命中后再走本流程。以下特征来自已观察样本，**只作线索，不作固定白名单**：

| 层级 | 候选特征 |
|---|---|
| native | `libLaoMu.so`、`libLaoMuXs.so`；Hook 页通常不是游戏主逻辑库 |
| dex | `com.android.support.LaoMu`、`com.android.support.Main`、`com.android.support.Menu`、`com.android.support.Preferences` |
| dex | `LaoMuXs0.LaoMuXS`；部分版本另见 `ByteHook` / `HookManager` 命名 |
| 菜单 | 菜单脚本通过 `window.injectedObject` 调 Java 桥 |
| 主逻辑库 | Cocos2d-x 样本常见 `libcocos2dcpp.so`；其他引擎按 `re-extract/SKILL.md` 分流 |

至少用两层的组合证据确认，例如 native 库名 + dex 菜单类，或 native 库名 + `injectedObject` 调用。只有一段相似字符串时，按普通改包或引擎专项流程处理，不强行认定老木。

## 1. 拉包与冻结输入身份

从已授权的设备和包名出发，先确认安装路径、版本、渠道和签名，再拉取 APK。机械操作统一走管线；需要 root 读取安装目录时使用 `04_scripts/_common/dev_pull_root.sh`，不直接改写设备文件。

至少记录：

- 包名、`versionName`、`versionCode`、安装来源；
- APK 的 `sha256`、大小和签名；
- 主逻辑库、老木 native 库各自的 `sha256`、架构和大小；
- 设备序列号、进程 PID 和当前 `/proc/<pid>/maps` 快照。

主逻辑库的哈希是后续坐标系的锚点。没有输入身份，不记录“某个偏移能用”。

## 2. 先抓菜单桥，不先猜游戏函数

在 dex、assets 或解包后的菜单资源中定位 JavaScript。重点搜索：

```text
window.injectedObject
startFunction
openInput
openInput2
saveInputValue
```

常见桥签名：

```java
startFunction(int idx, int value)
openInput(String idx, String initial)
openInput2(String idx, String title, String initial)
saveInputValue(int idx, int value)
```

用离线菜单回放或静态回调分析捕获每次点击的实际参数。Node 沙箱中可用 `Proxy` 或记录器替换 `window.injectedObject`：

```js
const hits = [];
window.injectedObject = new Proxy({}, {
  get: (_, method) => (...args) => {
    hits.push({ method, args });
  }
});
```

只跳过与真实 Hook 无关的页面门禁（例如本地无法完成的购买/联网弹窗），**不要改写桥方法名或 idx/value 参数**。idx 可能是数字或字符串，保留原始类型并在后续映射时显式归一化。

产出先是一张菜单表：

```text
显示名称 -> 控件类型 -> 点击/提交方法 -> idx 或输入参数 -> ON/OFF 值
```

菜单文案只能帮助命名，不能证明最终的 native 挂点。

## 3. 静态找候选函数与 Hook 页

对主逻辑库和老木 native 库分别处理：

1. 用 ELF 工具确认架构、段权限、导入表、导出符号和可读字符串。
2. 对主逻辑库可用 `llvm-nm -D --defined-only` 按 `Hero`、`Monster`、`damage`、`hurt`、`hp`、`coin`、`gold`、`drop` 等语义筛选候选。
3. 用 `llvm-objdump` 核对候选的入口、大小、调用点和参数寄存器；名字命中只是候选。
4. 对老木库查找 `dlopen`、`dlsym`、`mprotect`、`memcpy`、游戏库名、功能语义串和可执行 Hook 页。
5. 磁盘上的 `.main` 或代码段可能被加密、压缩或运行时才补齐；如果静态字节不完整，只读 dump 运行时已解密映射来补证据。

不要把菜单文案命中直接当挂点。优先找“被老木库改写入口”的游戏函数，再反查它是否接受菜单状态。

## 4. 运行时只读确认

从 `/proc/<pid>/maps` 找出游戏主逻辑库和老木库的映射。记录每段的起始地址、权限和 `file offset`；用 ELF `PT_LOAD` 和映射关系把静态 RVA 换到运行时 VA。多段映射、非零文件偏移或匿名段存在时，不要简单套 `base + RVA`。

用只读方式 dump 目标函数入口及其周围字节，与磁盘反汇编对照。优先使用现有的 KSU / `memdump64` 取证流程；不写进程内存，不用 Frida 硬顶会导致游戏退出的保护逻辑。

在 AArch64 样本中，老木常把入口改成：

```asm
adrp x17, <hook-page>
add  x17, x17, <stub-offset>
br   x17
```

反汇编跳板后逐项记录：

- 状态变量地址、宽度和默认值；
- 开关条件是整型倍率、字节开关还是其他表示；
- 修改了哪些参数寄存器，哪些值原样转发；
- 是否有负值、零值、溢出或类型保护；
- 跳回原函数的路径、原函数入口和返回值处理；
- 同一地址是否只是透传，还是实际做乘法/扣血拦截。

上层函数可能也被替换成跳板，但只负责转发原函数。必须检查跳板语义和原函数调用链，不能因为“函数名像功能”就选它。

## 5. 形成一条可复核的闭环

只有下面这条链能够逐项对应，才算抓点完成：

```text
菜单显示项
  -> 点击/提交的实际桥方法
  -> idx、value 或输入值
  -> 连续运行时状态槽
  -> Hook 跳板读取/修改的参数
  -> 最终被改写的游戏函数
  -> 游戏内行为
```

建议把结果写成表，最少包含：

| 菜单 idx | 控件 | 桥参数 | 状态地址/宽度 | 跳板动作 | 最终函数 | 版本/哈希 |
|---|---|---|---|---|---|---|

同时验证三种路径：

1. **OFF/零值**：状态为零时，跳板应转发原函数或保持原行为。
2. **ON/有效值**：只改变预期参数或状态，原函数必要副作用仍保留。
3. **边界值**：负值、零值、极大值、溢出和重复触发不产生未定义行为。

若状态地址或跳板指针只有顺序对应、没有直接读值证据，标为“强推断”，不能写成已证明的最终映射。需要调用计数、实际运行行为或只读采样补证时，按 `../re-implement/SKILL.md` 的可用性矩阵和调用计数要求执行。

## 6. 移植到原版时重新定位

拿到官方原版后，先记录新的 APK 和主逻辑库哈希，再按符号、字符串、调用点和函数序言重新定位。老木包的以下内容**全部只属于旧输入**：

- RVA 和绝对地址；
- 模块 base；
- Hook 页和状态槽地址；
- 二进制指纹；
- 菜单 idx 与状态槽的旧顺序。

原版函数序言或大小不一致时停止复用，按 `../re-implement/version-update-relocate.md` 重新定位；定位后再次验证菜单控制、ON/OFF、边界和关闭恢复。

## 7. 停止与回退条件

- 找不到稳定菜单桥或 idx：不要根据界面文案硬猜挂点，回到 dex/资源或热更脚本继续取证。
- 运行时保护会杀进程：改用只读映射、静态反汇编和离线回放，不反复 attach。
- Hook 页无法恢复、状态宽度不明或原函数调用链断裂：标为未闭合，不进入功能实现。
- 老木特征不足：回退到 `re-extract/SKILL.md` 的引擎路线或 `binge-memdiff.md`，不把本方法泛化成所有改包。
- 原版哈希、符号或序言不匹配：重新定位，禁止直接复制旧 RVA。

## 最小记录模板

```text
输入：包名/版本/渠道 + APK SHA-256 + 主逻辑库 SHA-256 + 设备/PID
菜单：显示名 -> 控件 -> 桥方法 -> idx/value
状态：地址范围 + 宽度 + 只读采样 + 默认值
静态：符号/函数大小/入口序言/调用点
运行：maps + Hook 页反汇编 + 原函数跳转
结论：菜单 idx -> 状态 -> 参数修改 -> 最终函数（PROVEN / NOT PROVEN）
```

## 关联入口

- `re-extract/SKILL.md`：改包家族与引擎分流。
- `binge-memdiff.md`：老木特征不成立时的通用内存差分路线。
- `../re-implement/SKILL.md`：功能实现前的候选矩阵、调用计数和 Hook 门禁。
- `../re-implement/hook-rules.md`：地址坐标系、ABI、生命周期和稳定性铁律。
