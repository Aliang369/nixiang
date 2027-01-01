# 逆向技能总纲

> 📍 `skill/SKILL.md`（相对仓库根）
> 读取、授权、协作与通用政策唯一入口：`../AGENTS.md`。本文件仅作按需知识索引，不另设优先级。
>
> **接入新菜单/受保护游戏前**：先读 `../AGENTS.md` §3.4「保护类游戏 / 新菜单接入先判交集」与 `re-analyze/protection/ace-tss.md`「新菜单接入先判交集」；不得把其他游戏的私有工程样例当硬要求。

---

## 这个技能是什么

安卓游戏逆向工程知识技能集，从 20 款游戏的分析报告中提炼。按实际操作顺序组织：拿到 APK → 分析识别 → 玩法抓取 → 功能实现 → 星光落地。

IDE 无关——Cursor / Kilo Code / QClaw / 任何 AI 都可使用。

---

## 技能层边界（2026-10-15 用户 m00007 定）

**技能只写通用机制**：跨游戏成立的操作步骤、判据、坑、工具用法。

| 内容类型 | 落点 |
|---|---|
| 通用机制（换任何游戏都成立） | 本技能目录（`skill/**`） |
| **单游戏实例/血泪/实测数值/事故经过** | `10_docs/{游戏}/技能先例.md`（或该游戏既有文档）；技能里只留一行「先例：见 …」 |
| 会漂移的注册表/清单（如 `STARRY_GAME_* → game_id` 全表） | 权威源文件（如 `GameConfig.h`、`SWITCH_GAME.md`）；技能不复制，只指过去 |
| 规范改动的经过与依据 | `10_docs/_state/规范变更日志.md` |

判断标准一句话：**这条内容换个游戏还成立吗？** 不成立 ⇒ 不是技能内容。

**清理节奏＝「触碰即清」**：不专门为清理开一轮；任何会话修改某个技能文件时，顺手把该文件里的单游戏细节迁到 `10_docs/{游戏}/技能先例.md`（注明来源章节与日期），技能侧只留一行「先例：见 …」，通用机制/规则/判据保留。

进度与队列见 `10_docs/_state/技能层待办.md`（完整体检 `twin_status.sh` 显示剩余量）。与入口文件同一条原则（入口 `AGENTS.md` = 通用规则 + 路由）。

---

## 按需知识索引（由 AGENTS.md 路由，不要求依次通读）

Codex 的 `.agents/skills/nixiang-*/SKILL.md` 是本索引及六个专题的短入口。按任务加载一个相关专题；客户端未发现技能时直接用下表。正文只在 `skill/` 维护。

### 第一步：这游戏什么情况？
0. 直接读 `../10_docs/_state/games/{游戏}.md` 当前摘要。`../10_docs/_state/current.md` 仅作导航快照，不要求先有索引行。
1. `re-analyze/SKILL.md` — 拆包→引擎判定→保护识别→登录方式→能不能改的总判断
   - `re-analyze/environment-min-path.md` — **「先过环境」最小路径**（用户说「先别做功能、菜单进游戏能正常玩才算完成」时先读：五步最小充分集 + 每步退出条件 + 「推迟到第二阶段」清单）
2. `re-analyze/protection/` — 保护组件识别与既有案例：
   - `_总纲_加固与校验全体系.md` — **分层模型 + 死法分类学 + 排查决策树（拿新游戏/卡点无思路时先读）**
   - `baidu-shell.md` — 百度 Sagittarius 加固
   - `ace-tss.md` — 腾讯 ACE/TSS（最危险）
   - `apksecure-shell.md` — APKSecure 加固壳（dev.mars.secure + libsecret.so：签名派生密钥 / 自检状态字 / 生命周期门）
   - `dex-integrity.md` — DEX 完整性 + 黑名单校验
   - `nesec-inmemory-dex.md` — 网易易盾新版 InMemoryDexFile 精确脱壳 + 无壳重建（4399 实机）
   - `root-check.md` — Root 检测
   - `other-sign-check.md` — libqkcheck / MT Killer / 其他签名校验
   - `kwprotect.md` — Kiwi VM + KwProtect 完整性网 + Q1 PM 证书（加固保护族，8/28 首测）
3. `re-analyze/login/` — 登录与签名问题：
   - `taptap-web-login.md` — TapTap 强制网页登录（三种 SDK 版本）
   - `qq-wechat-sso.md` — QQ/微信 SSO 限制
   - `antiaddiction-tapsdk-skip.md` — **TapTap 防沉迷「快速认证/实名」门禁改判**（点「使用」秒回＝运营商一键登录，改包救不了；要跳过须改 `$7.onSuccess`/`$7.onError` + `AntiAddictionImpl.login` 短路，含 `.registers` 血账）
   - `sign-spoof.md` — 运行时签名伪装（SignSpoof / MT Killer）
   - `server-rejection-triage.md` — 服务端拒绝/设备检测类提示的分流
4. `re-analyze/native-probe-on-device.md` — **真机探针范式**（非 root 机跑不了 Frida 时：
   探针编进自家 so + logcat，含装配点/基址符号/自检行规范）
5. `re-analyze/android-version-gotchas.md` — **Android 版本与厂商差异速查**
   （同一改包换机异常、隐藏 API 豁免失败、JNI 符号找不到、MIUI 不能注入点击等实证差异）
6. `re-analyze/device-forensics-batch.md` — **真机批量取证**（一次一条命令拿一屏状态；
   `logcat -d | grep` 取代匹配不到 `[Tag]` 的 `logcat -s`；清理前分类→保护→删除；`pm uninstall -k` 数据保留实测）
7. `re-analyze/large-decompile-index.md` — **大体积反编译产物（>10MB）索引化读法**
   （先建类型索引 + 锚点表（带文件哈希）→ 之后 `sed -n` 切片读；有 DLL 时用 `ilspycmd -t` 按类型取；
   大产物不入库、只登记再生成命令）。定位「功能逻辑在哪一层」见 `re-analyze/SKILL.md` §2 玩法层定位决策树

### 第二步：从改包提取玩法（或从零抓点）
1. `re-extract/SKILL.md` — 判断斌哥/老木家族 → 走对照还是从零
2. `re-extract/binge-memdiff.md` — 斌哥壳 memdiff 完整流程（最通用）
3. `re-extract/laomu-mod-extract.md` — 老木菜单抓点：菜单桥 → 状态槽 → Hook 页 → 最终函数
4. `re-extract/laomu-static-capture.md` — 老木静态抓点：拆包解菜单、跨过 LaoMu 开关、私有菜单直接复刻；静态缺口用缓存/只读补证
5. **已有星光包在跑、游戏内热更后功能失效** → `re-extract/hotupdate-fingerprint-recheck.md`
   （三查分流 → 只读重抓 → 离线复现发现逻辑先校准基线 → 两级指纹修复）
6. 没有斌哥/老木包时按引擎走：
   - `il2cpp-from-scratch.md` — Unity IL2CPP 从零抓点
   - `cocos-js-from-scratch.md` — Cocos JS 从零抓点 + jsc 解密
   - `hybridclr-runtime.md` — HybridCLR 热更抓点
   - `xlua-from-scratch.md` — xLua 抓点（**§六–§十一 已补**：零 il2cpp 注入路线 / 全局表白名单式 `__index` / 符号偏移与 hook 尺寸实测表 / 诊断与日志 / RPC 重发式伤害放大 / 坑清单；**§十二**＝运行时解密 dump + **定制头 Lua 5.3 字节码**解析，工具 `04_scripts/_common/lua/lua53_dis.py`）
   - 静态面无 Lua、要「读懂判定逻辑」时：`xlua-from-scratch.md` §十二 → 门控型需求转 `re-implement/unlock-pattern.md` 模式三

### 第三步：把功能写出来
1. `re-implement/SKILL.md` — 按 Hook 模式选择实现方式
   - `re-implement/mono-unity-main-thread.md` — Unity Mono 游戏：只钩 libmono 原生 `mono_runtime_invoke`、只在 UnityMain 线程 tick；禁止在 Android UI 线程 JIT/钩 JIT 方法；用内存加载的受管 Helper 接管按钮/写回存档
2. `re-implement/hook-rules.md` — Hook 通用铁律（必读）
3. 按需读取：
   - `damage-pattern.md` — 伤害修改（秒杀/无敌/全屏/敌我判定）
   - `economy-pattern.md` — 经济修改（货币/免支付/免广告/云存档）
   - `unlock-pattern.md` — 解锁修改（角色 dic 直写）
   - `utility-pattern.md` — 工具（加速/零CD/挂机修复/悬浮窗）
   - `anti-cheat-pattern.md` — 反作弊应对（服务端重放/JS反作弊/设备清理）
   - `anti-ban-analysis.md` — 封号风险与量级安全线（**写功能前必读**）
   - `code-review-checklist.md` — 审查边界入口（分阶段门禁与修复后直接影响面复查见 `../AGENTS.md`）
   - `version-update-relocate.md` — 版本更新重定位方法论（小版本失效 `hits=0` 时照做）

### 星光菜单落地
1. `starry-mod/SKILL.md` — 切游戏+**jniLibs 强制刷新**+构建路径+过检清单+设备指纹+**分发与装机红线**+**装机前置检查**（防封/兜底审计、TapTap 三查、game_id 独立）
2. `starry-mod/surgical-build.md` — 外科组装规则（含 so 自检）
3. `starry-mod/auth-chain.md` — 授权链路+登录永不过期
4. **Java 侧单游戏差异**（2026-11-11 起）→ `mod菜单/starry-mod-menu/docs/GAME_MOD_GUIDE.md` §八。
   游戏差异一律写 `com.starry.magic.games/<game_id>/GameHookImpl.java`，由 `core.GameHooks` 反射装载；
   框架类（`StarryApp`/`StarryInitProvider`/`MenuService`/`ModBridge`/`ModTarget`）不许出现具体游戏名。
   TapTap 强制网页登录＝`GameHookImpl` 里调 `TapLoginForceWeb`（该类已无包名白名单）。
   机器关：`bash 04_scripts/_common/check_framework_isolation.sh`（7 项，`preflight` 自动跑）。
4. 装机前产物门禁：`bash 04_scripts/_common/pre_install_gate.sh`（查项与逃生门以 `04_scripts/_common/stages.md`「查项总表」为准：查1–查10＋查12；查8 恒 SKIP，查11 已删除）

### 收尾与最小复现
1. [TOOLBOOK.md](../TOOLBOOK.md)「清理规则」「真机残留清理」— 保留输入、隔离重建、授权执行与设备分责。
2. [游戏收尾与最小复现清单](../10_docs/_templates/游戏收尾与最小复现清单.md) — 按需填写证据与未处理项。
3. [功能验收卡](../10_docs/_templates/功能验收卡.md) — 同一功能反复反馈或跨会话续查时，只保留最短判断链。
4. [证据索引 README](../10_docs/_templates/证据索引README.md) — 长日志目录先写决定性证据入口，后续会话不通读全量日志。

### IDA 分析 .so
1. `ida-plugin-flow/SKILL.md` — 按问题选步骤；仅有加密定位问题时触发扫描，通用政策见 `../AGENTS.md`

### 遇到坑 / 经验查阅
1. `re-lessons/SKILL.md` — 经验卡索引
2. `diagnosis-index.md` — 按症状选择最小诊断路径，再跳转专项技能；新建经验卡后可运行 `python3 -B ../04_scripts/_common/audit_experience_registry.py` 检查生命周期元数据。

---

## 通用政策与证据入口

查询交付现状优先使用 `delivery_manifest.py --summary`，阶段有效性用 `pipeline.sh <游戏> plan`；输入证据、雷电身份与会话占用、预检回执及退出码语义见 `../04_scripts/_common/stages.md` 对应章节。摘要缺证才展开相应来源；查询成功、历史 `done` 与当前验收通过分别判断。

授权、用户协作、信息增益预算、状态索引、经验生命周期、技能优化授权（按 AGENTS §7 自动优化规则）、清理与审查分阶段门禁统一引用 `../AGENTS.md`，此处不复制技术铁律或旧读取协议。

功能不对时的证据参考：`10_docs/_templates/经验_功能不对先Trace证实挂点偏移.md`（挂点、MI/MP、FieldOffset、`patch=` 计数）；行动前问题清单见 `../PLAYBOOK.md` §9.2。仅在任务需要时查阅。

---

## 配套文件位置

| 文件 | 位置 | 用途 |
|------|------|------|
| PLAYBOOK.md | 工作区根 | 完整流程手册（新游戏接手标准流程） |
| WORKFLOW.md | 工作区根 | 日常执行路径与检查点 |
| TOOLBOOK.md | 工作区根 | 工具状态与目录/清理规范 |
| 10_docs/_templates/ | 经验卡 | 踩坑经验文档（数量为历史记录，状态按 AGENTS.md） |
| 10_docs/{游戏名}/ | 游戏文档 | 20 款游戏的分析笔记 |
| 04_scripts/_common/ | 通用脚本 | env/decode/cleanup/seed 等 15 个 |
| mod菜单/starry-mod-menu/ | 菜单工程 | 19 个游戏模块 + auth-server |
