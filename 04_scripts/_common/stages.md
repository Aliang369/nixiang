# 机械操作管线 — 标准阶段定义（stages.md）

> 配套统一入口 `04_scripts/pipeline.sh`。本文定义全游戏通用的标准阶段、
> 前置条件与产物校验要求；每游戏的具体命令/参数在 `04_scripts/{游戏}/pipeline.json`。

**入口判定（第一步，2026-09-20 起）**：`ls 04_scripts/{游戏}/pipeline.json`——
- **存在** → 机械操作走 `pipeline.sh`（下方铁律）；
- `pipeline.json` 是机器可读真源：直接读目标 stage/字段即可规划下一步；下方阶段定义/门禁细节按需查，不必整读本文。
- **不存在**（未接入管线的存量游戏）→ 该游戏的 `04_scripts/{游戏}/surgical_*.sh` /
  `*_so_only.sh` / `inject_*.sh`，或 `mod菜单/starry-mod-menu/scripts/surgical_*.sh`
  即合法机械入口；**仍禁止手敲 adb/apktool/zip/ndk-build 命令序列**，报错时读脚本输出
  而不是换命令试错。
- **未接入管线＝欠债，不是合法常态**（2026-11-27 定）：本轮只要动过某游戏的机械操作，
  就必须在同一轮补上 `04_scripts/{游戏}/pipeline.json` 并跑通一次 `pipeline.sh <游戏> status`。
  本轮确实补不了的（脚本形态未验证、阶段判据未定），必须在 `10_docs/_state/games/{游戏}.md`
  写明「未接入原因 + 补齐条件」，否则视为未收尾。**没有「顺手评估」这种模糊档位**——
  要么接入，要么写清为什么不接入。

## 脚本分层与落点（2026-11-27 定）

判据一句话：**下一个版本 / 下一次出包还要不要跑它** —— 要，进 git；不要，只配待在 13。

| 类型 | 落点 | 生命周期 |
|---|---|---|
| 跨游戏通用门禁 / 工具 | `04_scripts/_common/` | 长期，随仓库演进 |
| 单游戏阶段编排 | `04_scripts/{游戏}/pipeline.json` | 长期；按上方入口判定必填 |
| 单游戏构建脚本（长期复用） | 已接管线：`04_scripts/{游戏}/`；未接管线：`mod菜单/starry-mod-menu/scripts/` | 长期，入 git |
| 平台适配版（`*_win.sh` 等） | 与蓝本同目录，文件名加平台后缀 | 长期，入 git |
| 一次性探测 / 试跑脚本 | `13_scratch/` | 单轮，收尾清空 |

平台适配版头部固定写法：`蓝本：<原脚本>；本文件只做平台适配，原脚本的断言、门禁、逐条目审计一条不减少；平台差异统一用 WIN: 注释标出`。

反例（2026-11-27 超维进化实测踩过）：把 Windows 出包适配脚本放进 `13_scratch/` 并在收尾清掉 —— 下次出包必须重写一遍。判断标准是「会不会重复用」，不是「这次用完没有」。
## 操作二分（大框架铁律，2026-09-09 定稿）

| 操作类型 | 唯一合法方式 | 说明 |
|----------|--------------|------|
| **机械操作**（拆包/打包/注入/移植/签名/构建/装机/清理） | `bash 04_scripts/pipeline.sh <游戏> <动作>` | 禁止直接敲 adb/apktool/zip/ndk-build/jarsigner 等命令序列；报错时读日志与校验输出，禁止换命令试错 |
| **分析操作**（逆向/锚点抓取/反作弊研判/方案设计） | 照常自由推理 | 产出必须落 `10_docs/{游戏}/` 文档（证据闭环不变）；状态机的"锚点抓取"阶段产出入文档、指针记录入 pipeline.json |

机械管线文件（pipeline.sh / _common/pipeline_contract.py / pipeline.lock）**变更纪律（对所有会话/所有模型一体适用）**：入口启动即校验
sha256 指纹（登记于 `_common/pipeline.lock`），被改动直接拒绝执行；**禁止随手修改，也禁止只改一边或绕过指纹门禁**。
合法参数修改走 pipeline.json 的 `params` 字段（game_id/版本/设备 serial 等——该改的给它改，脚本本体不动）。
确需改本体时，唯一合法姿势＝**同一提交**改 `pipeline.sh` / `_common/pipeline_contract.py` + 刷新 `pipeline.lock` 的
`shasum -a 256` 并 push（见文末「真要改 `pipeline.sh` 时的跨机姿势」）；权限不按模型档次划分，按任务范围与本节纪律划分。

## 管线原生命令（机械操作的全部动词）

```bash
bash 04_scripts/pipeline.sh <游戏> status          # 开工第一步：看当前在哪（同时钉硬约束 + 轮次台账）
bash 04_scripts/pipeline.sh <游戏> next            # 执行下一阶段（自动路由）
bash 04_scripts/pipeline.sh <游戏> next --loop 4   # 连跑最多 4 个阶段（逐次回显日志尾 40 行；失败即停）
bash 04_scripts/pipeline.sh <游戏> run <stage_id>  # 显式重跑某阶段（重跑前建议先 reset）
bash 04_scripts/_common/preflight.sh <文件...>     # 改完任何文件必跑的机器关
bash 04_scripts/_common/pre_install_gate.sh ...    # 装机前产物门禁（现 11 查生效：查1–查10 + 查12 TapTap 落地关；查11 加固凭证已下线）
```

辅助：`plan`（只读有效性与缺证）、`reset <stage_id>`（本阶段与下游回退 pending，保留执行来源）、`verify <stage_id>`（只读校验产物），
`log [N]`（只回显 `pipeline.log` 尾 N 行，默认 40）、
`round <功能#> <有效|无效|未测> [摘要]` + `rounds`（记迭代轮次 / 打假设矩阵，见「调试内循环」的轮次门禁）、
`gate <stage_id>`（只跑装机前轮次门禁，不执行阶段）。

### preflight 机器关（改完文件的必经之点，2026-09-09 起）

- 改完任何 `.sh/.py/.js/.json` 文件 → 必跑 preflight（bash -n / python compile / node --check / json.tool，多符号少括号立刻抓）
- 改完 `.cpp/.mk` → preflight 会 REMIND：必须重跑管线构建阶段验证（C++ 无独立语法检查器，构建才是检查）
- 管线阶段可在 json 里声明 `preflight` 文件列表（相对 workdir 或绝对路径）：执行阶段命令**前**自动过机器关，FAIL 即拦截——散装改脚本没过检查就跑，在管线侧不可能发生
- 会话纪律、授权边界与协作政策正文见仓库根 `AGENTS.md`；本文件只写机械操作细则，不另设一份通用政策。
- **bash 3.2 兼容门禁（2026-09-30 起）**：`preflight.sh` 对每个 `.sh` 追加调 `bash32_check.sh`，
  `✗` 计入 FAIL、`⚠` 计 REMIND：
  ① `$VAR` 紧跟非 ASCII（bash 把中文并进变量名 ⇒ `unbound variable`；一律写 `${VAR}`，
     实测 `$HAS_CXXSHARED（` 就是这么炸的；被 `\` 转义的字面量不算）
  ② bash 4+ 语法直接起不来：`mapfile` / `readarray` / `declare -A` / `local -n` / `${v^^}` / `${v,,}` / `;;&` / `&>>` / `&>` / `[[ -v x ]]`
  ③ `set -u` 下裸空数组 `"${arr[@]}"` / `${#arr[@]}` ⇒ 写 `${arr[@]+"${arr[@]}"}` 或用显式计数器 `NSRC=$((NSRC+1))`
  （另：`[[ … ]] && exit 0` 在 `set -e` 下会因假值退出 ⇒ 写成 `if … then exit 0; fi`）

### 装机前产物门禁 pre_install_gate.sh（2026-09-17 起，install 阶段必过）

> 来源：18 份会话记录审计——多游戏装机失败属机器可拦截错误（JS 拼接截断、so/dex JNI 配套不齐、
> P/Invoke 符号不符、滑块被 getRet 布尔读），每次都烧掉一整轮装机+用户实测。

```bash
bash 04_scripts/_common/pre_install_gate.sh \
  --js <注入JS产物> [--js <更多>] \        # 查1 JS语法（截断缺尾/语法错）
  --cpp <Mod源码> --dex <包内dex> [--dex <更多>] \  # 查2 JNI配套（so注册方法 vs dex声明）
  --so <so> --pinvoke-json <EntryPoint清单> \  # 查3 P/Invoke符号 vs so导出表
  --menu-json <菜单模板> --cpp <含getVal/getRet的源码>  # 查4 控件类型 vs 读取方式
  --runtime-menu-json <运行时控件清单>                     # 可选；用于查4，允许 Slider_/Toggle_ 前缀
  --apk <目标APK> --base-apk <官方底包> \                  # 查9 so/metadata 配套（IL2CPP 直装包必传）
  --expect-so-sha256 <sha> --expect-metadata-sha256 <sha>  # 查9 精确断言（可选）
```

- 各查独立可选（传了才查），有 FAIL 即禁止装机（exit 1）

**查项总表（2026-11-27 现状：查1–查10 + 查12 共 11 个编号，其中查8 恒 SKIP（已退役）、查11 已删除；「四查」是 2026-09-17 的旧称，别再用）**

| # | 管什么 | 起始 | 逃生门 |
|---|---|---|---|
| 查1 | 注入 JS 语法（截断缺尾 / 语法错） | 2026-09-17 | — |
| 查2 | JNI 配套：so 注册方法 vs dex 声明 | 2026-09-17 | — |
| 查3 | P/Invoke 符号：EntryPoint vs so 导出表 | 2026-09-17 | — |
| 查4 | 控件读取一致性：菜单 JSON vs `getVal`/`getRet`（只抓字面量调用） | 2026-09-17 | — |
| 查5 | 门禁串字面量存在性（**禁用 smali `#` 注释当门禁串**，汇编器会丢弃） | 2026-10-02 | — |
| 查6 | 轮次根因关：同功能连续 ≥2 轮无效必须留根因定案 | 2026-10-10 | `--allow-rounds` / `STAGE_NEXT_FORCE=1` |
| 查7 | 包内 `AndroidManifest.xml` 二进制形态（真 AXML 头 `03000800`） | 2026-10-15 | — |
| 查8 | ~~包内 so 构建戳 `STARRYSTAMP1:EPOCH=`~~ **已于 2026-11-21 退役**（OTA 下线 → 戳无读者）；门禁保留编号、恒 SKIP | 2026-10-16 | 无 |
| 查9 | so / metadata 配套（IL2CPP 直装包：只换一边 = 混搭 ⇒ FAIL） | 2026-10-19 | `SO_META_CHECK=0` |
| 查10 | 菜单 dex 新鲜度（dex 内 `starry-menu:<commit>` 必须等于当前 Java 源码 HEAD） | 2026-10-26 | 见下方「菜单 dex 新鲜度门禁」 |
| ~~查11~~ | ~~**加固凭证**：`09_test/<游戏>/harden/<apk_md5>.stamp` 与 APK md5 对应~~ **已删除**（2026-10-27 下线 → 2026-11-27 连同参数与停用件一并移除） | 2026-10-27 下线<br>2026-11-27 删除 | 无（`--allow-no-harden/--harden-reason` 已不认；`harden_gate.sh`/`harden_coverage.py` 已删） |
| 查12 | **TapTap 落地关**：探针＝dex 内 TapTap 登录/验签强信号（`GatekeeperRepository` / `com/taptap/sdk/kit` / `com/taptap/sdk/login`；斜杠形式，不误命中框架的点号常量），全不命中 ⇒ SKIP。落地证据：框架 dex（含 `com/starry/magic/games`）内出现本包名 ⇒ SPI 落地 PASS；传 `--base-apk` 时链路 dex 任一与底包不同 ⇒ 改包法落地 PASS；有 base 却全同且无 SPI ⇒ FAIL；无 `--base-apk` ⇒ WARN | 2026-10-28<br>2026-11-27 重写 | `TAP_MODE_CHECK=0`（须在装机报告写明理由） |

> 查11 已删除（加固体系整体移除，详见 `AGENTS.md` §6）；三款历史待办（冒险与征途/勇士之心/无限升级 `去加固_待办_20261027.md`）仅作历史记录。查12 依据＝用户 2026-10-28 定案「TapTap 验签/网页登录一律改包法」；落地证据只认两种：框架 dex 含本包名（SPI）或链路 dex 与底包有差异（改包法），manifest 按 UTF-8/UTF-16LE 双编码匹配。

- 查4 局限：只抓字面量索引调用（`getRet(4)` 形式）；变量传参（`getRet(n)`）靠人工核对
- **查9（so/metadata 配套）**：包内 `lib/arm64-v8a/libil2cpp.so` 与 `assets/bin/Data/Managed/Metadata/global-metadata.dat` 必须同换；只换一边=混搭 ⇒ FAIL。逃生门 `SO_META_CHECK=0`；两类都替换时只 WARN（机器无法判定二者同源，需文档/人工确认）。
- 检出 FAIL 若属故意保留（如兼容空实现），须在装机报告显式说明并经用户确认才可放行
- 与 preflight 职责区分：preflight 管"改完源文件"的语法；本门禁管"装机前"的产物交叉核对
- **装机脚本内建门禁（2026-09-30 起）**：`install_*.sh` 应自带门禁并"不过即 exit 1 阻止装机"，
  避免依赖"记得手动跑"。先例 `04_scripts/勇士之心/install_ysxz.sh`：自己从 `Games/YsxzPatchJs.h`
  用 `R"YSXZJS\((.*?)\)YSXZJS"` 提取注入 JS → `pre_install_gate.sh --js … --menu-json …`
  → 失败直接 `exit 1`；要跳过必须显式 `SKIP_PRE_INSTALL_GATE=1`（并在装机报告说明原因）。
- **双态支持（2026-09-30 起）**：`install_*.sh` 要同时支持 root 机与非 root 机——
  非 root 读不到 `/data/app/**`，md5 校验不可用，改用组件指纹
  （`VERIFY_MODE=sig`：`dumpsys package` 里本包独有组件 + 打印 `versionName=`/`signatures=`）；
  序列号支持 `SERIAL` 环境变量覆盖，便于临时装到第二台测试机而不改 `.device_serial`。

### 菜单 dex 新鲜度门禁（2026-10-26 起，出包阶段必过）

**背景**：出包脚本「模板优先」——模板在就跳过 apktool/smali 现编。模板一旦停在旧日期，改过的 Java 永远
进不了包（无限升级 vc1637「重启后功能全关」、镇邪人 `7f94233e`／`a3748024`，两天三次同一根因）。

```bash
# 1) 改过 app/src/main/java 后必刷（release 现编 + 注入构建戳 + 写 build_info.txt）
bash mod菜单/starry-mod-menu/scripts/wxsj_refresh_menu_tpl.sh          # → templates/wxsj_menu_current/
# 2) 派生字体线模板（如 vc1637）
bash mod菜单/starry-mod-menu/scripts/wxsj_vc1637_menu_tpl.sh
# 3) 出包前/装机前任一时刻校验（模板或成品包都行）
bash 04_scripts/_common/menu_tpl_gate.sh --tpl <模板目录> --dex-name classes4.dex
bash 04_scripts/_common/pre_install_gate.sh --apk <成品APK> --menu-dex <成品APK> --menu-dex-name classes4.dex
```

判据：`build_info.txt` 的 `source_commit` 与 dex 内 `starry-menu:<commit12>` 都必须等于
`git log -1 -- app/src/main/java` 的提交。`menu_tpl_gate.sh` 退出码 1 = 过期（禁止出包）；
`--allow-stale` 仅用于复现历史产物，用了必须在汇报里写明。

### 装机验收口径：干净安装（2026-10-19 起，install 阶段必做）

> 依据：我的勇者 7.6.3 —— 2026-10-18 只在「已热更过的旧机」做同签名**覆盖安装**验证通过就交付，
> 2026-10-19 在干净机（全新安装）复现启动约 7 s 必崩。**覆盖安装 ≠ 首装验收。**

- **任何对外分发 / 换设备的包，install 阶段必须包含一次「卸载 → 全新安装 → `post_install_precheck.sh`」**；
  覆盖安装只作附加证据（需要保留用户数据时才用）。
- 未做干净安装时必须显式标注 `NOT PROVEN：仅覆盖安装验证`，**不得写成"已交付 / 用户实测通过"**。
- 卸载属破坏性操作（连带清 `/sdcard/Android/data/<pkg>` 与 app 私有数据），**须先取得用户同意**。
- 判定证据：同一包、同设备的预检记录（`13_scratch/<英文目录>/precheck_*`，如 `ppkdc2`），「干净安装」那条的 pid 与时间戳可核对。

## Windows 执行环境与中文路径（**规范正文＝`AGENTS.md` §3.2「Windows 构建四禁」**；本节只留实测理由、命令与坑，不复述规范）

### ① 唯一合法执行环境 = Git Bash

- 所有 `.sh` 一律在 Git Bash 里跑：`"C:\Program Files\Git\bin\bash.exe" -lc "bash 04_scripts/xxx.sh"`。
- **禁止**用 PowerShell/cmd 直接执行 `.sh`；也**禁止**用 pwsh 直接调 `ndk-build.cmd` / `gradlew.bat` 当构建入口（它们只允许被脚本内部调用）。
- 出处（原先散落在双机协作文档，未进本入口 → 新会话反复漏读）：`10_docs/双机协作/双机同步方案.md`「`04_scripts/**/*.sh` 的唯一合法执行环境」、`10_docs/双机协作/发给Win端AI的提示词.md`「绝对不要用 PowerShell 或 cmd 执行 `.sh` 脚本」。

### ② 编译/打包的输出目录必须纯 ASCII，且必须在工作区内

- 实测（2026-11-25，三组隔离试验）：ndk-build **读**含中文的源码路径正常；只有**输出绝对路径含中文**时 clang 报 `unable to open output file ".../mod菜单/..."`，因为 GNU Make 4.3(Win32) 把 `mod菜单` 转成 `mod??`。
- 正确姿势：`NDK_OUT` / `NDK_LIBS_OUT` / apktool 解包目录 / 暂存 dex 一律指向 `13_scratch/<tag>_ndk/`、`13_scratch/<tag>_stage/`（纯 ASCII），编完把产物拷回中文路径。
- 参考实现：`04_scripts/999秒幸存者/mxcz999_build_so.sh:62-123`（`nonascii()` 自动判定 + ASCII 暂存）、`04_scripts/黑暗领域/haly_build_so.sh`、`04_scripts/黑暗领域/haly_pack_win.sh`。
- **禁止**把构建目录放到工作区外（如 `E:\nx_build`）：不在清理/交付范围，收尾必漏。
- gradle 的 `sdk.dir` 坑：仓库里的 `mod菜单/starry-mod-menu/local.properties` 是 mac 路径且被 git 跟踪 ⇒ 脚本应「移走该文件 + 设 `ANDROID_HOME`」，跑完移回；**不要手写 `sdk.dir`**（转义易错，实测写成空值会让 gradle 直接 FAIL）。

### ③ Windows 适配自检（统一入口）

```bash
bash 04_scripts/_common/preflight.sh --strict-win <本次改动的脚本.sh> <其他文件...>
```

显式列出适配脚本。语法、bash 3.2、坑位和 `check_win_compat.sh` 一并检查；严格模式缺检查器、兼容检查出错或命中均阻断，未传 `.sh` 返回用法错。一般脚本仍按普通 preflight 对平台分支给 REMIND；`--sweep` 不代替指定文件。

## 标准阶段表（新游戏从模板生成后按此裁剪）

| # | stage_id | 名称 | 前置 | 后端命令形态 | 产物与校验 |
|---|----------|------|------|--------------|------------|
| 1 | `check_apk` | 官包核对 | — | md5/大小/包名核对（对照 02_apks 登记） | 官包指纹入 json |
| 2 | `dump` | 拆包 dump | 1 | decode_apk.sh + Il2CppDumper / jsc 解密 | dump.cs 等产物存在 |
| 3 | `anchor` | 锚点抓取 | 2 | 分析性阶段（AI 自由推理），产出落 10_docs | 锚点文档路径入 json |
| 4 | `impl_mod` | 功能实现 | 3 | new_game_mod.sh 四件套 + 填 TODO | Mod/Entry/mk 三件套存在 + 构建通过 |
| 5 | `build_so` | 构建 so | 4 | ndk-build（私有 mk + 独立 obj；**换证书须先 `xxd -i` 重烘 `CertPinned.h`**，只换 dex/assets 无效） | so 含游戏标签 + JNI_OnLoad 导出 + md5 入 json；后端防呆四件套：**绝对路径 NDK_OUT/LIBS_OUT + obj stamp（mk/探针开关变化清 obj 重编）+ 链接活动保险（有新 .o 而 so 未变=FAIL）+ 菜单串按字节校验**（范本 `04_scripts/魂坠深境/hzsj_build_so.sh`） |
| 6 | `surgical` | 外科注入 | 5 | surgical_{游戏}_{版本}.sh（迭代场景后端配 `*_so_only.sh`，见下方内循环） | 注入包存在 + so 标签复核 + **包内 so md5 == build_so 产物**（旧 so 混包直装防线） + **若替换了 `libil2cpp.so` 就必须同时替换 `global-metadata.dat`（查9 配套关；2026-10-19 我的勇者首装闪退）** |
| 7 | `sign` | 签名 | 6 | uber-apk-signer | 签名包存在 + hash 入 json |
| 8 | `device_ready` | 设备准备 | — | adb devices / connect（MuMu `127.0.0.1:5555`，重启后端口可能变 16384）/ 端口转发（MT MCP `adb forward tcp:8787 tcp:8787`） | 目标设备在线 |
| 9 | `install` | 装机验证 | 7,8 | **装机前必过 `_common/pre_install_gate.sh` 查1–查9**（JS 语法/JNI 配套/P/Invoke 符号/控件读取/门禁串/Manifest 形态/构建戳/**so-metadata 配套**，见上方专节；**优先由 `install_*.sh` 内建并自动阻止装机**）→ adb install（须真机授权；大包 push+pm install；覆盖安装失败不自动卸载；非 root 机用组件指纹校验，见 `VERIFY_MODE=sig`） | 安装成功日志 + **`_common/verify_installed_apk.sh` 设备包 md5 == 本地 APK**（root 真机加 `--su`；非 root 机改组件指纹；防"装机成功"假象装旧包） + **干净安装预检**（见上方「装机验收口径：干净安装」；只做覆盖安装须标 NOT PROVEN） |
| 10 | `archive` | 收官归档 | 9 | 文档/游戏摘要 + 单游戏投影校验 + `_common/archive_scoped_git.sh` 白名单**提交并推送 origin/main**（用户口令「git」= 提交+推送连体；仅明确不想推送时才 `--no-push`） | 目标摘要有效 + 唯一正式包/裁剪清单存在 + 远端已同步 |
| 11 | `archive_close` | 状态收口提交 | 10 | pipeline 写回 archive done 后，运行 `_common/archive_close_git.sh --game {游戏}`；校验游戏范围无漏提交/未跟踪文件，自动生成 `10_docs/{游戏}/delivery_manifest.json`，与 `pipeline.json` 状态一并提交并推送 | manifest 存在且 APK/artifact hash 可核对；本作路径无未提交状态 + 远端已同步 |

规则：
- **顺序执行**：`next` 只取第一个 pending 阶段；跳步=用 `run` 显式指定（会做前置检查，前置未满足直接拒绝）。
- **失败即停**：阶段失败状态置 `failed` 并附日志路径；禁止换命令绕过，修完原因后 `reset` 该阶段重跑。
- **产物即证据**：每阶段完成把产物指纹（md5/标签检查结果）写回 json——"改错文件返工"由此兜底：下一阶段前置校验产物指纹，改动过的产物立刻暴露。
- **inputs 快照与陈旧度（2026-09-10 起，防旧产物直装）**：阶段完成时记录上游产物 md5 快照。快照≠现状 = 该阶段过期：① 仍处 done 的过期阶段被**自动回退 pending**（上游产物一变化即触发，`reset 上游忘重跑下游`不再可能装旧包）；② 过期链路上的阶段**拒绝执行**并点名环节（改了源码没重编 so、换了 so 没重打 APK 都会拦），remedy = `reset <被点名阶段>` 后 `next` 连跑；③ 产物未变化的重跑不引发级联（幂等）。`pipeline.json` 状态文件与 `*.md` 活文档不参与指纹/新鲜度判定。
- **每游戏一份 pipeline.json**，位于 `04_scripts/{游戏}/pipeline.json`；新游戏按本节阶段定义生成（或由 `new_game_mod.sh` 生成第五件套）。
- 日志统一追加至 `04_scripts/{游戏}/pipeline.log`。完整日志是本地可再生物，
  `.gitignore` 已排除；Git 只保留结论、决定性日志行和复现命令。

## 调试内循环（最高频场景：改 Mod → 重打 → 装机 → 看日志 → 再改）

已有外科底包的迭代**不需要重走完整标准阶段**，管线标准动作（**2026-10-03 起动词已原生在 pipeline.sh**）：

```bash
bash 04_scripts/pipeline.sh <游戏> status                  # 开工第一步：硬约束生效条目 + 管线状态 + 轮次台账
bash 04_scripts/pipeline.sh <游戏> reset build_so          # 回退构建阶段
bash 04_scripts/pipeline.sh <游戏> next --loop 4           # 连跑最多 4 个阶段（build_so→surgical→device_ready→install）
bash 04_scripts/pipeline.sh <游戏> log 40                  # 只回显日志尾 40 行
bash 04_scripts/pipeline.sh <游戏> round 1 无效 "改了 X"    # 记一轮「改→装→实测」结果
```

- 旧命令形态（`_common/stage_next.sh <游戏> status|next|auto N|log N|rounds|round|gate`）仍可用：
  它现在是**同义转发器**，只转发到上面的原生动词，不再自己实现逻辑（P1/P4/P5 已并入 pipeline.sh 本体）。
- **轮次门禁（P4）**：同一功能连续 3 轮「改代码→装机→用户实测仍无效」时，含 `install` 的阶段**直接拒绝执行**（exit 3）并打印假设矩阵；先跑 `rounds` 把矩阵填完贴给用户定方向，再谈继续。仅当用户当轮明确要求「再试一次」才用 `STAGE_NEXT_FORCE=1` 放行（会大声留痕）。台账落在 `10_docs/<文档游戏名>/轮次台账.tsv`。
- **Windows 编码（2026-10-03 已根治）**：`pipeline.sh` 顶部固定 `PYTHONIOENCODING=utf-8` / `PYTHONUTF8=1`，Windows 侧不会再因状态符号 ⬜/✅ 触发 `UnicodeEncodeError: 'gbk' codec ...`（旧版靠包装器注入垫片绕过，现已进本体）。

### 存量未接管线：已有星光包只重打 dex/APK/重装（2026-09-29）

只改 Java/dex、Manifest 或菜单资源时，不需要重编 native，直接运行该游戏的外科脚本；脚本内部一次完成构建、签名、产物验证、可选安装。若 C++/so 改过，先跑该游戏的 `*_build_so.sh`，再走同一条外科链。

```bash
# 默认：构建+签名+验证，不安装
bash mod菜单/starry-mod-menu/scripts/surgical_<game>_<ver>.sh

# 构建+验证+覆盖安装（只做已授权的真机测试）
STARRY_INSTALL=1 SERIAL=<serial> bash mod菜单/starry-mod-menu/scripts/surgical_<game>_<ver>.sh

# 复用现有正式包，只验证+安装；不跑 Gradle/apktool/smali/签名
STARRY_INSTALL_ONLY=1 SERIAL=<serial> bash mod菜单/starry-mod-menu/scripts/surgical_<game>_<ver>.sh
```

- 验证不要依赖 `/tmp` 里上一轮残留的 dex/JS：验证脚本应从 APK 重新解出 `classesN.dex` 和 so，按包内实际字节判定。
- 重新签名后完整 APK md5 会变化；混合包判断必须比较 dex md5、so md5、包结构/Manifest，不得用整个 APK md5 代替。
- 游戏提供独立验证入口（如 `sjzz_verify.sh`）时，外科脚本和装机单跑都应调用它，避免两套判定漂移。

- **防旧包直装是自动的（2026-09-10 起）**：reset 上游后忘 reset 下游不再需要记——上游产物一变化，
  过期的下游 done 阶段自动回退 pending（终端会打 `⚠ 自动回退 [...]`），连跑 `next` 整条链刷新；
  改了源码直接 `run` 下游会被陈旧度门禁拒绝并点名过期环节。产物未变化的重跑不会级联（幂等）。
- surgical 阶段的 `command` 配 `*_so_only.sh` 后端（每游戏 pipeline.json 自行声明；so_only 语义=已有底包只换 so 重签，不碰原包）
- 装机后的**观测采集属分析操作**（非管线阶段，AI 按诊断需要执行并记录）：
  - `adb logcat -s StarryMagic StarryTrace`（功能/hook 日志）

### Manifest / 资源查看：aapt2 正确形态（2026-10-02 起，写死别再猜）

查看包内 `AndroidManifest.xml`（注入后核对 `application@name`、Activity、权限、`usesCleartextTraffic` 等）：

```bash
# ✅ 正确：xmltree 必须配 --file 指定包内路径
"$AAPT2" dump xmltree --file AndroidManifest.xml <apk>

# ✅ 正确：图标/启动 Activity/版本 一眼看
"$AAPT2" dump badging <apk> | grep -E "^(package|launchable-activity|application-icon)"

# ❌ 错误形态（会直接报错，别再试）
"$AAPT2" xmltree <apk>              # 缺 dump 子命令
"$AAPT2" dump xmltree <apk>         # 缺 --file AndroidManifest.xml
```

- `AAPT2` 默认取 `$HOME/Library/Android/sdk/build-tools/<ver>/aapt2`（macOS）；先 `ls` 取最新版本号，不要写死。
- **门禁串必须能在包内二进制里查到**：`unzip -p <apk> 'classes*.dex' | grep -c -F -a -- '<字面量>'`。
  **绝不要把门禁串写成 smali `#` 注释**——汇编器会丢弃注释，产物里根本没有该字面量，
  而"文本包含"式门禁仍显示通过（2026-10-02 疾风骑士为此连续 2 轮装机失败）。
  机检入口：`04_scripts/_common/pre_install_gate.sh --apk <apk> --needle '<字面量>'`（查5）。

### 日志采集（保信号）

- 首选摘要器：`bash 04_scripts/_common/logtriage.sh --serial $SERIAL --tag StarryMagic:V --tag Mod_Menu:V [--pattern '<ERE>'] [--out 13_scratch/.../run.log]`（只读 logcat，按 tag/关键字切片、截断超长行、单列崩溃哨兵）。
- 判定 hook 只 grep 白名单关键字：`hooked se::evalString`、`logic splice`、`[MODMOD] names:`、`REPORT`、`feature #`；不读整段日志。
- 收尾把决定性行写进 `10_docs/{游戏}/evidence_日期/README.md`，**完整 logcat 不入库**；崩溃哨兵（`data_app_crash`/`data_app_native_crash`/ANR）与功能验证分开，不因“日志里还没出现 X”就改代码。

### 设备批量拉取铁律（2026-09-21 起：先量后拉）

逐文件 `adb exec-out` 在文件多时**必然超时且可能丢 stdout**（勇士之心实测：
`files/res` 下 22,000 个 json，首版逐条拉取 10 分钟超时、零产出）。规则：

```bash
# 1) 先量：文件数 + 总量
adb -s $SERIAL shell "su -c 'cd <dir> && find . -name \"*.js\" | wc -l; du -sh .'"
# 2) >50 个文件或 >20MB → tar 单流一次拉走
adb -s $SERIAL exec-out "su -c 'cd <dir> && tar -cf - \$(find . -name \"*.js\")'" > out.tar
tar -xf out.tar -C <dest>
```

- 只拉**分析需要的类型**（`*.js` + `version`/`config`/清单），资源序列化数据
  （`import/*.json`）不纳入分析拉取。
- 拉完必须**逐文件比对设备端 md5**，数量与指纹全对才继续。
  - `adb shell ls /data/system/dropbox/`（闪退归因：`data_app_crash`=Java 层、`data_app_native_crash`=native 层，分开计数）
- 迭代收敛后把最终 so 指纹与验证结论落 10_docs 游戏文档

### 测试与验收时序（2026-12-14 起：授权范围内可先自测，人工保留终审）

- 授权范围内 AI 可先跑已接入的 L2 自动预检/只读取证；有当轮设备授权且 CUA/无障碍/管线基建已接入时，可做**可逆** UI 导航，用截图/界面树证明可见状态，用 `logcat`/探针/行为证据证明功能生效；不靠猜坐标，截图不单独当生效证明。
- **游戏级更严约束优先**（例如单游戏明确「别控制屏幕」）：这类游戏不做任何屏幕控制，只走日志/`/proc`/frida 取证。
- 需要人工实测时，说明测什么/成功标志/看哪条证据再等待；等待期间不轮询业务日志、不臆测故障、不抢改代码，只允许被动崩溃哨兵（`data_app_crash`/`data_app_native_crash`/ANR）。用户回「正常」即按约定收官，不主动复查业务日志；「有问题」才抓 logcat/dropbox。
- 需要用户配合用操作请求卡最小一组，能自动化完成的不再请用户代点；以有区分力实验为准，**无信息增益即停**。人工保留终审、不可逆操作与主观验收。

## 收官口令（用户说「收尾+正式包+清理+git」时，AI 展开此清单）

压缩顺序：**验证正式包 → 裁剪 `08_output` → `13_scratch/<英文目录>` 整目录清空（`trash_paths.sh` dry-run→apply，权威正文见 `10_docs/tools/05`「收尾清理」）→ 私有工程四缓存清理（`clean_private_menu_builds.sh`）→ 修 pipeline 快照 → 文档状态（`10_docs` 旧版本口径删）→ `archive_scoped_git.sh` 提交推送**。每一步先打印实际路径/影响；缺底包、缺正式包或签名校验失败即停止。

### 收官脚本参数契约表（2026-10-10 追迹迷城收官复盘 P0-4 落地）

> 踩坑背景：收官链上**两种清单长得像但互不通用**（prune 清单 vs trash 清单），2026-10-10 实测各踩一次返工。

| 脚本 | 典型入参 | 清单 / 输入契约 | 通过判据 | 常见报错 → 正解 |
|---|---|---|---|---|
| `prune_output_final.sh` | `<游戏输出目录> <保留APK> --apply --manifest <文件>` | **写** prune 清单：`removed:[{name,size,md5}]` | 目录只剩唯一正式包 | 无参数 ⇒ 打 usage（`<游戏输出目录>` 与 `<保留APK>` 均必填） |
| `trash_paths.sh` | `--tag <标签> --path <相对路径>…`（可多个）`[--apply]`；建议先 `--suggest --game <游戏>` | **吃**清理（trash）清单：**显式 `--path` 列表，禁通配符** | dry-run 先打印解析后的绝对路径 + Trash 目标；含 tracked 文件的路径**直接拒绝**（rc=1）；`--suggest` 只打印 `--path` 草案 | `ERROR: 路径含已入库(tracked)文件，禁止清理` ⇒ 从清单剔除该路径（确实要清才加 `--allow-tracked`）；`--suggest` 报 rc=2 ⇒ 忘了 `--game` |
| `pipeline_record_cleanup.py` | `--game <游戏> --manifest <文件>`（或 `--removed name:size:md5`） | **只吃 prune 清单**（键 `removed:[{name,size,md5}]`） | 输出「已更新」或「无需修改: 指定路径未出现在 pipeline 快照中」 | `错误: 至少需要一个 --removed 或 --manifest 条目` ⇒ 传的是 **trash 清单**，改传 `正式包裁剪清单_*.json` |
| `check_state_hash_sync.py` | `--game <游戏> --manifest <prune 清单>` | 本游戏摘要含完整 md5 和 sha256，实时投影行 ≤400 字符；显式指定快照时附查索引行 | `OK … row_chars=N` | 不一致核对本游戏真源，不手工补看板 |
| `archive_scoped_git.sh` | `--session <ID> --message <说明> --path <白名单路径>…`；另 `--no-push` / `--staged-only` / `--dry-run` / `--require-clean-paths` | 只提交已认领范围，提交与推送分别报告 | 正常按 `push_main` 回执，不额外联网对号 | 非零须查回执；`PENDING` 才能下次获准同步补推，分叉或占用停止，不强推 |
| `archive_close_git.sh` | `--game <游戏> [--no-push] [--message <说明>]` | 管线状态收口 + 生成 `delivery_manifest.json` | 同上 + manifest `--check` 通过 | 同 `archive_scoped_git.sh`（同一处 rc 修复）；manifest `--check` 仍在其后先跑 |
| `check_release_clean.sh` | `--tag <文件名前缀> --so <so>` | `--tag` 是**文件前缀**（大小写敏感，如 `ZjmcMod`），**不是**游戏名或版本号 | 扫描命中 + 无禁用串 | `没找到扫描对象` ⇒ 传 `Games/<Tag>Mod.cpp` 的前缀 |
| `axml_inspect.py` | `<AndroidManifest.xml> --assert-map` | 平台属性 res id 真值表（`KNOWN_ATTR_RES_ID`，值取自 android.jar） | `[assert-map]` 无 FAIL（rc=0） | `[FAIL] <android:xx> res id 期望 … 实际 …` ⇒ 补丁器写错了 res id（见 TOOLBOOK #48/#55） |

1. 文档收尾：游戏文档更新（结论/证据/遗留）；详情写入
   `10_docs/_state/games/{游戏}.md`，只更新对应 one_line，集中维护时刷新看板。反复反馈的
   功能补 `10_docs/_templates/功能验收卡.md`，多日志证据补
   `evidence_日期/README.md`。
   文档 hash 同步自检：`python3 04_scripts/_common/check_state_hash_sync.py --game {游戏} --manifest 10_docs/{游戏}/正式包裁剪清单_日期.json`。
2. 正式包：**先确认当前 `08_output/{游戏}` 里有哪些包**（用户手动增删，可能已空）。
   核对指定正式包签名/哈希后，执行 `bash 04_scripts/_common/prune_output_final.sh 08_output/{游戏} {正式包} --apply --manifest 10_docs/{游戏}/正式包裁剪清单_日期.json`；最终目录只保留一个正式 APK，被删候选包/idsig 的 hash/大小入清单。
   目录为空或正式包不存在 → 报告并停下，不要从 `13_scratch` 里翻中间包冒充正式包。
   icon / 菜单模板是**按需交付物**（2026-10-05 用户定）：仅「新游戏首次交付」（`08_output/{游戏}` 下无 `delivery_*`）或用户当轮点名「图标和菜单模板」时，才用 `bash 04_scripts/_common/finalize_game_delivery.sh --game {游戏} --apk {正式包} --icon-source {原图} --menu-template 10_docs/{游戏}/{id}_menu_template.json [--prune --sync-doc] --apply` 生成 delivery 目录（icon 512/144 + 模板副本 + 字段自检）；其余收尾**不传这两个参数**（脚本默认跳过、不建 delivery 目录），裁剪与文档片段分别走上面的 `prune_output_final.sh` 与 `--sync-doc`。

   **收尾固定命令**：
   - 看状态用 `--brief`：`bash 04_scripts/pipeline.sh {游戏} status --brief`（全量 status 仅在需要硬约束全文/台账时用）。
   - `next` 报 `missing …<某阶段产物>` 且该阶段已跑过 ⇒ 先按产物裁剪清单登记清理
     `python3 04_scripts/_common/pipeline_record_cleanup.py --game {游戏} --manifest 10_docs/{游戏}/正式包裁剪清单_日期.json [--apply]`（先 dry-run），
     `bash 04_scripts/pipeline.sh {游戏} plan` 核对当前有效性；`verify <stage> --set` 只能恢复输入与产物仍匹配的原执行记录，不能为旧产物补造构建来源；**禁**手改 stage 的 `verify` 语义。
   - 真机残留清理：**已获当轮授权收尾**时才跑 `bash 04_scripts/_common/cleanup_device_re_residue.sh --deep`（先 `--dry-run` 看范围；**禁手打 rm 名单**）。
     **未获授权时（复盘/分析/纯文档会话）不跑该脚本**，只做定向核验并报告待处理项。
3. 官包归位：`02_apks`（用户手动管理，AI 不探测不整理）；本轮是否有原版以**用户声明**为准。
4. **滚动物清理＝13_scratch/<英文目录> 零保留（2026-12-31 口径）**：临时产物统一落 `13_scratch/<英文目录>/`（游戏名拼音/包名英文，如 `ppkdc2`），
   收尾时该游戏子目录**整目录删除、零保留**，不设「怕断证据链」
   「下次还能用」「崩溃现场要留」的例外；`10_docs` 只留当前版本口径，旧版本迭代文档删（git 追溯）。
   旧临时目录 `03_decompiled`/`05_ida`/`06_dumped`/`07_patched`/`09_logs`/`09_test`/`11_proj_tools`/`12_images` 已取消，不得再建（`preflight.sh` 编号单义闸门会拦）。
   **所有游戏一律按新方法做（含旧游戏更新时）**：旧游戏脚本不批量回溯改，但下次动到该游戏必须把该游戏的临时产物落点改到 `13_scratch/<英文目录>/`，不得沿用旧式 `13_scratch/<tag>_xxx` 或旧目录。
   权威正文＝`10_docs/tools/05`「收尾清理」（含理由与 tracked 文件处置），本节只给命令。
   **mod-menu 私有工程缓存**：每个 `mod-menu/mod-menu-games/{game}` 还要执行 `bash 04_scripts/_common/clean_private_menu_builds.sh --game {game} --apply`，清 `build/`、`.gradle/`、`host/build/`、`host/.cxx/`；清完再跑 `clean_private_menu_builds.sh --game {game}`，应报「无可清理缓存」。
   中文路径先 `git config core.quotepath false`；删除只用显式路径（禁通配）。模板：
   ```bash
   bash 04_scripts/_common/trash_paths.sh --tag {游戏}_{日期} \
     --path 13_scratch/<英文目录>
   ```
   默认 dry-run，核对路径/大小/Trash 目标后再加 `--apply`（整个 `13_scratch/<英文目录>` 移入 `99_archive/_trash` 隔离）。
   清完跑 `bash 04_scripts/_common/check_cleanup_residue.sh --game <本轮目录名>` 复核：仅检查本游戏的 `13_scratch` 子目录，零残留才可提交，有残留即 FAIL（`workspace_health.sh` 第 9 段同一判据）。
   - **唯一输入先移出**：设备只读拉取的官方底包（`13_scratch/**/base.apk`）、签名私钥等删了就再也拿不到的
     对象，收尾前先移到 `02_apks` 或用户指定位置 ——**不留作 `13_scratch` 的例外**。
   - **含已入库(tracked)文件的路径脚本直接拒绝**（如 `13_scratch/**/_复现说明_*.md`、`dynsyms.txt`）：
     先把内容并入 `10_docs/{游戏}` 当前版本口径，再 `git rm` + 白名单提交；收尾口令即该类删除的授权来源，
     汇报里须列出删掉的 tracked 文件。
   - **旧版本 dump 不再留档**：下一版接手直接重跑 Il2CppDumper；旧版挂点对照写进
     `10_docs/{游戏}/抓点_锚点_{新版本}.json` 的旧版本字段（2026-10-14 蛋壳战机实测：1.1.7 两份 dump
     ≈321 MiB 当天生成当天清，等于白跑一轮）。
   - **清理后必须同步修正 `{游戏}/pipeline.json` 快照**（2026-09-19 补，弓箭传说2 踩坑；2026-09-20 起脚本化）：`archive` 执行前的 `check_stale` 会遍历**所有祖先阶段**的 `inputs` 快照逐个比对 md5，被清理删掉的中间产物（unsigned APK、`07_patched` 留证、用户手动删除的 `02_apks` 官包）会让它判定「上游链路过期」并拒绝执行。**七处全清后修快照不是可选项**：旧「清理越彻底越跑不过」已由脚本化修快照消解，**不再以「保留产物」当规避手段**。先跑 dry-run：

   ```bash
   python3 04_scripts/_common/pipeline_record_cleanup.py \
     --game {游戏} --manifest {清理或裁剪清单}.json
   ```

   核对输出后加 `--apply`。脚本默认**保持 `verify` 的原类型**（真产物语义），只删除
   对应 `artifacts`/下游 `inputs`、把原 md5 追加到 stage `note`，并写 `cleaned: {"日期": [路径]}` 说明「产物已在收尾清理中删除，属正常」。新的 `provenance` 独立保留执行时输入与输出，清理不得删改。
   `archive.verify` 仍应显式声明应清理的中间产物。**顺序：清理 → 脚本修快照 → 跑 `archive`**。

   旧行为改坏的条目可用 `pipeline_record_cleanup.py --game {游戏} --restore-verify [--stages ...] [--apply]` 还原（只动生产阶段）。

   **禁止手改 stage 的 `verify` 语义**：清理产物只能通过 `pipeline_record_cleanup.py` 登记；`verify` 保持真产物语义。`plan` 区分 `CLEANED`、`STALE`、`NOT_PROVEN`；输入未变且正式产物证据完整时，不因已登记清理的中间文件而要求重建。真正需要该中间文件的新执行仍先再生成。

   **manifest schema**：脚本认 `removed_paths` /
   `removed_roots` / `removed` 三种键，条目可以是字符串路径，也可以是带 `name` 的对象
   （`name` 会补成 `08_output/{游戏}/{name}`）。`prune_output_final.sh` 产出的裁剪清单
   用 `removed: [{name,size,md5}]`，**可直接喂给脚本**，无需手改：

   ```bash
   python3 04_scripts/_common/pipeline_record_cleanup.py \
     --game {游戏} --manifest 10_docs/{游戏}/正式包裁剪清单_日期.json --apply
   ```
5. 设备残留：真机会话按 TOOLBOOK「真机残留清理」回收证据与残留
6. **git 固化**：优先用 `_common/archive_scoped_git.sh --path ... --message ...`，
   只提交本任务白名单，**提交后默认推送 origin/main**（用户口令「git」= 提交+推送连体，
   不需要再问「要不要推」）。仅当明确不想推送时才加 `--no-push`，且必须在汇报里写明
   「已提交未推送 + 远端落后几个提交」。push 冲突/网络失败则保留本地提交并明确报告，
   不自动强推。
   如果已经用 `git add` 精确暂存，可加 `--staged-only`；该模式不会再次 `git add`，只校验暂存区全部落在显式白名单、过空白门禁后提交并推送。
   若白名单文件可能混有其它会话改动，加 `--require-clean-paths`。该检查会在提交前确认白名单路径没有未暂存改动；有混合改动时先做 hunk 级暂存，再走 `--staged-only`，禁止用路径级 `git add -A` 直接吞入无关改动。

   **提交时机**：先完成本轮获准的执行、证据记录和清理登记，再提交白名单改动。用 `plan` 明确尚未完成和缺证项，不强行把所有阶段写成 done；`verify --set` 不重写原构建输入或产物指纹。

   **三条共享文件硬规则**：

   a. **共享文件禁止路径级 add**：`10_docs/_state/current.md`、`10_docs/_state/archive_index.md`（仅独立维护时写）和 `10_docs/_state/底包再获取台账.md` 均须显式列入白名单。沿用 `NIXIANG_SESSION`，勿动他人暂存。
   只能先内容级暂存再提交：
   ```bash
   # 内容级暂存：只把本会话的块写进索引，他人改动原样留在工作区
   python3 04_scripts/_common/stage_shared_file.py --path <共享文件> \
     --drop-block '<标记>::<块首正则>' --drop-pattern '<唯一标记>' --assert-absent <他人标记>
   bash 04_scripts/_common/archive_scoped_git.sh --staged-only --message "…" --path <共享文件>
   ```
   `archive_scoped_git.sh` 已内置硬门禁：共享文件存在未暂存改动时，路径级 add 直接 exit 1 并给出上面两条命令。
   `stage_shared_file.py` 只写索引、不动工作区（他人改动原样留在工作区），并自带**截断语句门禁**：被丢弃的行若以 `= + , ( \` 结尾且下一行被保留，报错 exit 4（防只按标记串丢弃、留下他人无标记续行）。

   b. **共享文件核验看实际差异，不用 `grep 标记串 = 0` 代替**：读 `git diff --cached`（或 `stage_shared_file.py` 打印的「索引 vs HEAD」差异）确认归属，并回看 `git diff --cached --stat` 的改动量是否与预期一致。

   c. **目录白名单会顺带纳入他会话新文件**：**优先给字面文件路径，少用目录路径**；提交前用 `git diff --cached --diff-filter=A --name-only` 确认归属，误入的用 `git restore --staged -- <path>` 撤下。
   `--path` 只传**非忽略**路径（2026-09-20 实测）：传 `.gitignore` 覆盖的
   `mod菜单/**/app/src/libs*/` 下副本时，`git add -A` 打印「ignored by one of your
   .gitignore files」并返回非 0 → 脚本 `set -e` 中止，已暂存内容需 `git reset` 收拾
   （`obj*/`、`.gradle/` 实测不中止）。星光项目收官只提交
   `app/src/main/jniLibs/arm64-v8a/libstarry_magic.so` 那份（gradle 实际打包的），
   其余同内容副本在收尾清单写明「忽略目录副本，保留未暂存」。
   脚本有 `git diff --check` 空白门禁：**文件尾部多余空行会中止提交**，先归一化再提交。
   查未提交改动时只查白名单路径，不要全量 `git status`（会把无关会话的改动全打出来）：
   `git status --porcelain -- 04_scripts/{游戏} 10_docs/{游戏} 10_docs/_state`。
7. 管线写回 `archive=done` 后，运行
   `_common/archive_close_git.sh --game {游戏}` 收口状态，避免手工补第二次提交。
   **降级路径（2026-09-21 补）**：若该游戏 `pipeline.json` **没有 `archive` 阶段**
   （存量游戏常见），第 7 步无对象——跳过 `archive_close_git.sh`，改为
   在 `pipeline.json` 的 `notes` 与本轮新阶段 `note` 里记录收官事实（提交号/产物指纹），
   并在汇报里注明"该游戏未接入 archive 阶段，无收口提交"。
8. 验证收口：本任务相关路径无未提交改动；若工作区仍有无关改动，列表报告且不纳入提交。本游戏摘要投影通过，不要求重写看板；汇报 CLAIM/VERDICT/EVIDENCE。

## 现有脚本资产的角色

113 个存量脚本（surgical_* / *_so_only / inject_*）是各游戏各阶段的**后端**，pipeline 只做
路由/状态/校验，不重写。存量游戏可逐步接入（出包时顺手），新游戏出生即接入。

`_common/` 下与「跑管线」直接相关的现成能力（**动手前先看这里，禁止重造**）：

| 脚本 | 角色 | 触发场景 |
|---|---|---|
| `pipeline.sh` + `pipeline_contract.py` + `pipeline.lock` | 状态机本体（**禁随手改；确需改只按「同一提交 + 刷新 lock + push」**，详见文末跨机姿势）。原生带：硬约束钉行 / 轮次门禁 / 内循环 `next --loop N` + `log` / `status [--brief]` / `plan` / `verify --set` / UTF-8 输出 | 所有机械动词 |
| `stage_next.sh` | pipeline.sh 的**同义转发器**（旧命令形态兼容层，不再自己实现逻辑） | 旧习惯命令 / 文档里的旧写法 |
| `preflight.sh` | 阶段执行前的语法/格式机器关 | 阶段声明 `preflight` 时自动调用 |
| `bash32_check.sh` | macOS bash 3.2 兼容门禁（本仓脚本都要在 3.2 下跑） | 新增/改 `*.sh` 后 |
| `pre_install_gate.sh` | 装机前产物门禁 | 装机前 |
| `finalize_game_delivery.sh` | 收尾交付一键（delivery 目录 + prune + 文档片段） | 用户说「收尾」 |
| `prune_output_final.sh` / `archive_scoped_git.sh` / `stage_shared_file.py` | 08 裁剪 / 白名单提交推送 / 共享文件入库 | 收尾 |
| `trash_paths.sh` | 受控删除（**拒绝仓库根/.git/01_tools/02_apks/08_output**） | 清理 |
| `dump_es2_ext.sh` / `dump_es2_ext_device.sh` | es2 补充 dump（宿主端 / 设备端）；`ANDROID_SERIAL` 选设备 | Unity es2 无法常规解包时 |
| `scan_mod_cpp.sh` | 扫 `Games/*Mod.cpp`：ast-grep 规则 + 文本级硬禁项 | 新增/改动 Mod 后自查 |
| `gradle_cn_mirrors.py` | 在 `build.gradle` 各 `repositories{}` 前插国内镜像（Gradle 下大 jar 挂 socket read 时） | Gradle daemon 卡 "Starting a Gradle Daemon" |
| `merge_gradle_wrapper.py` | 把发行版分片 jar 合回 `gradle-wrapper.jar` | wrapper jar 缺失/损坏 |
| `run_audit_tests.sh` ＋ `test_*.py` | 治理回归测试（链接/约束/经验卡/交付 manifest/`archive git` 退出码契约） | 改治理脚本后 `--docs-strict` |
| `test_archive_git_exit.py` / `test_delivery_manifest.py` | 单项回归：`archive_*` 两入口的退出码契约 / manifest 生成（一次性临时仓库） | 改动这两个环节后 |
| `workspace_health.sh` | **工作区一屏体检**（10 项）：冲突标记 / 两个索引新鲜度 / 规则↔门禁映射 / 入口体量 / 文档覆盖率 / 摘要陈旧 / Git 状态 / 产物体积＋收尾残留 / 文档引用完整性（断链、经验卡 evidence 与 merged_commit）；**红线未过 rc=1** | 独立维护或用户明确要求，非日常游戏收尾 |
| `check_cleanup_residue.sh` | **`13_scratch` 零保留检查**：`13_scratch` 一级条目（英文游戏目录，如 `ppkdc2`）有残留即 FAIL、非英文目录名/根下散落 WARN；`--game` 可单查；**只报不改** | 收尾提交前；`workspace_health.sh` 第 9 段自动调用 |
| `obfuscate_menu_dex.sh` | **注入 dex 的 R8 混淆入口**：`<jar\|class目录> <输出.dex>`。组件类 / native `FindClass` 目标 / 注入脚本写进游戏 Manifest 的类保留原名，其余改名到 `com.starry.magic.o/**`（仍在 `com/starry` 子树内，`cp -R com/starry` 拷得到）。规则＝`mod菜单/starry-mod-menu/app/inject-dex-rules.pro` | **所有** `*_build_dex.sh` 的 dex 产出步骤（已 11/11 接入）；手工出 dex 时 |

> **脚本可发现性**：`04_scripts/_common/scripts_index.tsv` 由 `gen_scripts_index.py` 生成，
> 列出全部公共脚本的一句话用途与「是否孤儿」。**"孤儿"只表示没有任何规则/脚本/文档提到它，
> 不代表可删** —— 处置只有两种：补进本表路由，或迁 `legacy_tools/`。`preflight` 会校验该索引新鲜度。

**游戏侧「配置化 + 诊断分档」（C1/C2）的通用规范见 [`GAME_CONFIG_PATTERN.md`](GAME_CONFIG_PATTERN.md)**：
C1 = 把「会变的数值」抽成设备侧配置文件（读不到就回内建默认；**加键仍要重编**，所以首次要抽全）；
C2 = 把只在排障时要的诊断/扫描代码抽成编译期开关（`STARRY_DIAG` / `WOR_DIAG_FULL`，整段 `#if` 才省体积）。
给某款游戏加配置化**动手前先读它** —— 三条边界、两条互不兼容的接线路线（Mono 的 `StarryConfig` vs
native 自读）、热重载做法、四条验收与可 grep 的日志锚点都在里面。

- **清理禁通配符（P9）**：删除一律写**显式名单**，先打印解析出的绝对路径复核、删后复扫一次；禁止 `_*.py`、`rm -rf <dir>/*` 这类会命中库内文件的通配符（历史事故：误删 16 个已入库 tracked 脚本，靠 `git checkout` 才救回）。
- **真要改核心管线时的跨机姿势**：`pipeline.sh`、`_common/pipeline_contract.py` 与 `_common/pipeline.lock` 必须同次提交；锁同时记录两个核心文件的 SHA-256。修改后运行隔离回归和 preflight，再通过授权推送入口同步。分叉、占用或权限失败时保留本地提交并报告，不自动合并、变基、强推或绕过指纹检查；另一台在明确同步成功后再接手。


## 装机预检与验收阶梯（2026-10-27 从 `AGENTS.md` §6 移入；2026-12-14 同步 L3 措辞）

### 执行时输入证据与续跑

- `input_paths` 显式登记源码、配置、驱动脚本或输入目录；`input_excludes` 只排除生成文件，不能排除真实依赖。`input_params` 选择 JSON 参数字段；`input_tools` 记录明确工具的实际可执行文件身份，`input_env` 只把指定环境项纳入摘要，不输出其原值。动态依赖尚未声明时，不声称已经完整覆盖。
- 阶段命令前记录 `attempt`，只有命令、产物校验、前后输入一致性及原子状态写入全部成功才形成 `provenance`。失败不覆盖原有成功来源；执行中断或结果不明时先核对实际副作用，不盲目重试。
- `verify`、`plan` 不写状态；未知校验类型阻断。无产物阶段须显式 `completion: command`，仅说明命令完成，不证明验收。结构化回执可用 `json_equals` 校验确切字段。
- `next` 只对具有执行证据且全部受影响阶段均声明 `replay_safe: true` 的链自动回退；安装、预检、归档等副作用阶段不能因此自动重放。历史 `done` 无执行来源时保留记录并显示 `NOT_PROVEN`，不事后补造快照。

### 雷电实例身份与会话占用

- `ldplayer_identity.py --console <实际控制台路径> --index <索引>` 只读交叉检查 `list2`、控制台返回的序列号和启动标识；多个 `--index` 可核对多个已运行实例。不会启动实例或按端口猜选；真机序列号不在此接口范围内。
- `workspace_coord.py device --device-action claim|check --session <会话> --console <路径> --index <索引> [--serial <已知模拟器别名>]` 复用现有登记目录与锁。每次重新观察身份；同一实例别名共用资源键，重启不自动续用占用，冲突不抢占。
- 只释放本会话明确持有的资源：`workspace_coord.py device --device-action release --session <会话> --device-key <回执资源键>`。释放无需连接设备，也不会停止实例；路径认领与设备占用分别释放。
- 试点安装、预检通过 `device_claim.serial_file` 声明门禁；调用方须提供 `NIXIANG_SESSION`、`NIXIANG_LDPLAYER_CONSOLE`、`NIXIANG_LDPLAYER_INDEX` 并先持有对应占用。入口重新检查身份与归属，但**占用不是安装、卸载、清数据或运行游戏的许可**。可信授权签发尚未接入，破坏性操作继续阻断。

### 只读摘要与机器预检结果

- 只查询现有交付记录时，使用 `python3 -B 04_scripts/_common/delivery_manifest.py --game <游戏> --summary`。它不修改清单、管线状态或 Git 对象；`--check` 也不再写入 Git 对象。摘要的包名、版本来自项目声明，不代替包内解析。查询退出码 `0` 只表示成功返回结果，仍须读取 `status`、`missing` 和 `next`。
- 多个 APK 候选不按阶段顺序猜选；由 `params.delivery_apk` 明确选择已登记产物，未明确则返回缺证。普通摘要不确认运行证据、L3 或操作许可；原有历史验收记录不被改写。
- `post_install_precheck.sh` 必须有明确目标。接入安装绑定时，同时传 `--serial-file <目标记录> --install-stamp <安装回执>`，在首次设备调用前核对目标及包名；可另传 `--serial` 作一致性断言。缺失、旧格式或不一致的安装回执不能自动放行。只传 `--serial` 的兼容入口不证明与安装回执绑定；目标字符串一致也不证明实例唯一或当前操作获准。
- 预检结果由 `precheck_result.py` 输出结构化 JSON，并在已创建证据目录时原子写入 `13_scratch/<包名>/precheck_<时间>_<进程>/result.json`；`--result-file` 可另写调用方指定且父目录已存在的稳定回执路径，试点管线校验其状态、放行字段、游戏和包名。其中保留执行返回码、目标范围、观察事实、证据指纹、缺失项和人工测试放行字段；完整日志按证据路径展开，不需要重复通读。
- 预检 `0` 仅用于必需标记、完整观察窗口与回执写入全部成功；`3` 表示阻断；`4/5` 表示缺证或观察中断；`6` 表示结果无法写入。主动退出不等于崩溃，也不等于完成。人工放行提示在回执成功之后输出，仍不代替 L3 终审；调用方必须保留原始退出码，不能以日志关键词判断通过。
- 已接入的安全安装入口仅做覆盖安装，失败停止，不从历史环境开关推定卸载或清数据许可。身份与占用接口见上节；它们不提供可信操作授权签发，现行授权与破坏性操作确认要求继续生效。
- `session_stats.py` 按 UTF-8 字节统计工具输出，与模型 token 分开；工具未调用只作范围复核线索，不直接判定缺检。离线回归入口为 `test_workflow_safety.py`、`test_delivery_manifest.py`、`test_pipeline_contract.py`、`test_ldplayer_identity.py` 和 `test_workspace_flow.py`；在 `04_scripts/_common/` 运行 `python3 -B -m unittest test_workflow_safety test_delivery_manifest test_pipeline_contract test_ldplayer_identity test_workspace_flow`。设备命令必须使用替身，不据此宣称真实设备验收通过。
