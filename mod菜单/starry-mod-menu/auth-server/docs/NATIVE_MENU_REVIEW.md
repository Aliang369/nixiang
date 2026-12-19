# 原生菜单上报、审核与按版本放行（2026-12-17）

本模块与旧「菜单模板」「游戏列表」**完全独立**：独立数据表（native_menu_*）、独立接口
（/v1/native-menu/*、/v1/admin/native-menu/*）、管理端独立 Tab「游戏列表（新）」，页内再用二级 tab 分「游戏列表（新）」和「待审核上报」。
不读写旧表 games / menu_templates / menu_template_features / feature_flags。

## 数据表

| 表 | 说明 |
|---|---|
| native_menu_games | 原生菜单自己的游戏列表（由客户端上报自动建立；审核通过后出现在页面的「已上线」列表）；enabled 为整款游戏的「游戏状态」总开关，默认开启；auth_mode 为「登录模式」：off=免登录（默认，不强制登录但仍允许自愿账号登录）/ account=账号登录（客户端未登录锁功能）；auth_mode 不关闭账号登录/注册/心跳 |
| native_menu_versions | 一次上报的不可变清单快照（按 game_id + fingerprint 唯一）；status: pending / approved / rejected / retired |
| native_menu_devices | 每个版本的上报设备、首次/最近上报时间、上报次数 |
| native_menu_feature_policies | 每个版本、每个功能 key 的放行布尔值 + 解锁方式（单选）：unlock_type（free / vip / custom / points）、vip_level、points_cost、points_mode（day=24 小时 / permanent=永久） |
| native_menu_custom_accounts | 定制专属绑定：版本 + 功能 key + 社区邮箱解析出的 wp_user_id（一个功能可绑多个账号，同一邮箱只保留一条） |
| native_menu_point_unlocks | 积分解锁记录：wp_user_id + game_id + feature_key 唯一；day 记录 24 小时到期时间，permanent 到期为空 |
| native_menu_point_logs | 星光后台本地积分扣减日志：账号、游戏、功能、模式、消耗积分、扣前/扣后余额、时间（与社区真实扣分联动） |

## 客户端接口

### POST /v1/native-menu/report

请求体：

```json
{
  "game_id": "starry_self",
  "device_id": "dev_...",
  "app_version_name": "1.0.0",
  "app_version_code": 1,
  "manifest": { "schemaVersion": 1, "gameId": "...", "tabs": [] }
}
```

`manifest` 是完整静态菜单快照（tabs → sections → items；含 id / type / actionId / label /
description / defaultValue / min / max / step / options / maxLength / confirm / risk /
requires 等）。服务端规范化后按排序键序列化并取 sha256 作为内容指纹；同一指纹只保留一个版本，
重复上报只累计 report_count / last_reported_at / 设备记录。有界校验：总 JSON ≤ 256 KiB、
tabs ≤ 20、每 tab sections ≤ 50、总 items ≤ 200、label ≤ 128 等，非法返回 400。

成功返回 data：

```json
{ "fingerprint": "...64位hex", "version_id": 1, "status": "pending",
  "version_label": "v1", "feature_count": 12, "allowed": [], "game_enabled": true,
  "auth_mode": "off",
  "feature_rules": {
    "combat.godMode": {"type": "vip", "vip_level": 1, "vip_name": "超级会员"},
    "combat.freezeTimer": {"type": "custom"},
    "resources.infiniteCoins": {"type": "points", "points_cost": 30, "points_mode": "day"}
  } }
```
`feature_rules` 只列出非免费功能（免费项缺省）；`type` 单选 free / vip / custom / points。

未审核（pending）、已拒绝、已停用、未知指纹一律 allowed=[]。
`allowed` 是按该指纹（该清单版本）审核后放行的功能 key 数组。
`game_enabled=false`（后台「停止游戏」）时，即使版本已审核通过，`allowed` 也一律返回 []。

### GET /v1/native-menu/entitlement?game_id=&fingerprint=

按服务端指纹查当前放行：data = { game_id, fingerprint, status, version_id,
version_label, feature_count, allowed, game_enabled, auth_mode, updated_at }。未知指纹 status=unknown、allowed=[]。
auth_mode（off=免登录 / account=账号登录）是游戏级登录模式，只控制客户端是否强制登录，与版本状态、账号身份能力（enabled 决定）无关，未知指纹也会带出。
已知指纹同时返回 `feature_rules`（同上）。

### GET /v1/native-menu/terms

客户端「使用条款」弹窗内容：未配置时返回内置默认文案；后台设置页保存后返回自定义文案（title / subtitle / highlight / lines / email），客户端缓存到 `starlight_terms` SharedPreferences 并在下次打开条款弹窗时生效（离线沿用上次缓存/内置默认）。

### POST /v1/native-menu/account-access

按登录账号返回功能解锁状态。请求体：`{game_id, fingerprint, device_id, token}`；
token 必须有效、未撤销、未过期、同游戏同设备（否则 401）。返回 data：

```json
{ "game_id": "...", "fingerprint": "...", "points": 120, "vip_level": 1, "vip_name": "超级会员",
  "features": {
    "combat.godMode": {"ok": true, "expires_at": null},
    "resources.infiniteCoins": {"ok": true, "expires_at": "2026-12-19T09:59:44+00:00"}
  } }
```

- 会话单设备：同一社区账号同时只保留 1 个有效会话（第 2 台设备登录会撤销该账号全部旧会话）；客户端在 account-access / points-unlock 收到 401 或 5 分钟心跳校验失败时自动清理本地登录态并提示「账号已在其他设备登录，本机已退出登录」。
`features` 覆盖该版本所有非免费功能：VIP 按实时会员等级（>= 所需等级、过期即降级）判定；定制按邮箱绑定的 wp_user_id 判定；
积分规则下，VIP 会员（vip_level >= 1）直接 `ok=true` 免费使用，普通用户按解锁记录（永久或未到期）判定。`rules` 未命中时 `ok=false`。社区库不可用返回 503。

### POST /v1/native-menu/points-unlock

积分解锁购买。请求体：`{game_id, fingerprint, device_id, token, feature_key}`。

- 功能必须已放行且解锁方式为 `points`；否则 400。VIP 会员（vip_level >= 1）直接免费使用：返回 `cost=0, expires_at=null, already_unlocked=true`，不扣积分、不写扣减日志/解锁记录。普通用户在有效期内重复点击返回 `already_unlocked=true, cost=0`，不重复扣分。
- 扣分走 WordPress CLI → Zibll `zibpay_update_user_points`（负值扣减）：同步更新 `wp_usermeta.points` 与 `points_record`，积分不足返回 400 `积分不足（当前 N 积分）`。
- 本地写 `native_menu_point_logs` 扣减日志 + `native_menu_point_unlocks` 解锁记录（day = 当前 + 24 小时，permanent = 到期为空）；本地落库失败时尝试通过 Zibll 补偿回滚积分。
- 成功返回 `{feature_key, unlock_mode, cost, expires_at, already_unlocked, access}`，其中 `access` 与 account-access 的 data 同结构。

## 管理端接口（均需后台登录，沿用 /v1/admin 的 require_admin）

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | /v1/admin/native-menu/overview | 顶部统计 |
| GET | /v1/admin/native-menu/games?q=&state=published / pending / all&page=&page_size= | 原生菜单游戏列表（只读本模块的表）；按 `native_menu_games.created_at DESC, id DESC` 排序，即游戏创建时间倒序、同时间 id 倒序，与旧「游戏列表」一致，不受菜单版本或最近上报时间影响 |
| POST | /v1/admin/native-menu/games/{game_id}/status | { enabled: true/false } 开启游戏 / 停止游戏（整款游戏总开关） |
| POST | /v1/admin/native-menu/games/{game_id}/auth-mode | { auth_mode: "off"/"account" } 切换登录模式（免登录 / 账号登录；新菜单无卡密） |
| GET | /v1/admin/native-menu/vip-levels | 社区后台当前配置的会员等级（Zibll pay_user_vip_*）：[{level, name, enabled}]，供解锁下拉选择 |
| GET | /v1/admin/native-menu/terms | 后台设置：读取使用条款配置（title/subtitle/highlight/lines/email）与默认值 defaults |
| POST | /v1/admin/native-menu/terms | 后台设置：保存使用条款配置（标题/副标题/首行强调/正文每行一条最多 8 行/联系邮箱）；客户端通过 `GET /v1/native-menu/terms` 获取并缓存到 starlight_terms |
| GET | /v1/admin/native-menu/point-logs | 「积分消耗」Tab 日志：q（账号邮箱 / UID / 功能 key 模糊）、game_id、page、page_size；返回 native_menu_point_logs 记录（含游戏名/功能名/解锁方式/消耗积分/扣前扣后余额） |
| POST | /v1/admin/native-menu/versions/{id}/rules | { keys:[itemKey...], unlock_type, vip_level?, points_cost?, points_mode?, custom_emails? } 设置解锁方式（单选）；批量即传全部功能 keys |
| GET | /v1/admin/native-menu/pending | 待审核版本列表（跨游戏） |
| GET | /v1/admin/native-menu/games/{game_id}/versions | 某游戏的全部清单版本 |
| GET | /v1/admin/native-menu/versions/{id} | 版本详情 + 功能列表（含 allowed）+ 与基线 diff + 上报表 + 完整 manifest |
| POST | /v1/admin/native-menu/versions/{id}/policies | { allowed: [key,...] } 保存放行开关（仅限该版本已有 key） |
| POST | /v1/admin/native-menu/versions/{id}/approve | { note?, allowed? } 通过并发布（pending/rejected → approved） |
| POST | /v1/admin/native-menu/versions/{id}/reject | { note? } pending → rejected |
| POST | /v1/admin/native-menu/versions/{id}/retire | { note? } approved → retired（立刻停止该版本授权） |
| POST | /v1/admin/native-menu/versions/{id}/restore | retired → approved |

## 功能块口径（2026-12-18）

本地 `MenuContentBody` 会把 `inputItemId` 指向 INPUT 的 ACTION 隐藏，并把它的按钮绑进那张 INPUT 卡片（例：
`gameplay.customInput` + `gameplay.customApply` 是本地 1 张卡）。后台的显示口径与此一致：

- `feature_count` 按**功能块**计数；只有 INPUT + 绑定它的 ACTION 合并（其它类型不合并）。
- 详情返回 `blocks`（按块，`member_keys` 列出块内 item key）和 `item_count`（原 MenuItem 数）。
- 勾选一个块的放行会写入它的全部 `member_keys`；`allowed` 仍是 item 级 key 列表，客户端门控不变。
- 旧版本 features_json 没有 `inputItemId` 时，从不可变 `manifest_json` 重算，兼容已上线数据。


## 新 mod 菜单数据上报与看板（2026-12-18）

独立于旧 `online_presence` 与旧看板，只分 **游客 / 账号** 两态，不写任何卡密逻辑。

| 表 | 说明 |
|---|---|
| native_menu_presence | 当前在线快照：game_id+device_id 唯一，identity(guest/account)、wp_user_id、first_seen_at、last_seen_at、report_count、last_manifest_fingerprint、last_app_version(_code) |
| native_menu_daily | 按北京时间自然日的活跃台账：stat_day+game_id+device_id 唯一，identity、wp_user_id、first_seen_at、last_seen_at、report_count |

### 客户端上报 POST /v1/native-menu/presence

```json
{"game_id":"starry_self","device_id":"dev_...","token":"<账号会话token，游客为null/空>",
 "app_version_name":"1.0.0","app_version_code":1,"manifest_fingerprint":"..."}
```

- 只接受形态合法的 device_id（dev_+32/40 位小写 hex），否则 400；game_id 必须在 native_menu_games，否则 counted=false。
- token 必须是有效、未撤销、未过期、同 game_id 同 device_id 且有 wp_user_id 的 SessionToken → identity=account；否则 identity=guest（身份以最近一次上报为准，账号退出后能回到 guest）。
- 服务端时间（UTC）落库；北京时间（UTC+8）切自然日。上报失败不影响客户端功能，下次心跳重试。
- 客户端：启动 / 每次打开菜单 / 账号登录退出后立即上报，运行期每 5 分钟心跳（同旧 presence 节奏）。
- 不读不写旧 online_presence / auth_events / feature_flags / games。

### 开屏 Toast `GET /v1/native-menu/startup-toasts?game_id=<game_id>`

与旧 `/v1/bootstrap` 的 `startup_toasts` 共用 `auth_service.startup_toasts_for_game` 同一查询：只取 `toast_messages.enabled=1`、`scope=global` 或 `scope=game` 且 `game_id=...`、`toast_key` 以 `startup` 开头的行，按 `sort_order,id` 升序。返回 `{"ok":true,"data":{"game_id":"...","startup_toasts":[{"id":1,"content":"...","type":"info"}]}}`。

客户端 `RemoteNativeMenuGateway` 在进程首次成功拉取后经 `LocalMenuHost.StartupToastListener` 交给 `MenuShellActivity`，程序启动（Activity onCreate）后数据到达即在根视图的 `StartupToastHost` 上按返回顺序显示纯文字 Toast（无 icon）每条 3 秒（本进程只播一次，失败下次打开菜单重试）。后台「开屏 Toast」的全局/单游戏、启用、排序均生效。

### 管理端看板 GET /v1/admin/native-menu/dashboard（「看板数据（新）」Tab）

返回 online_window_seconds、total_online、online_account、online_guest；today_active_devices /
today_account_devices / today_guest_devices、d7_*、d30_*、all_*；online_by_game（姓名、game_id、
online/account/guest、today_*、d7_*、d30_*、all_*）与 last_presence_at。
在线 = last_seen_at 在 online_window_seconds 内的去重设备（同设备多游戏只算 1 台，账号优先）；
活跃 = native_menu_daily.stat_day 的自然日窗口内去重设备（真正按日台账，不拿 last_seen 推断历史日）。

管理端为独立侧栏 Tab「看板数据（新）」（section `page-dashboard_new`），旧「数据看板」不再包含新 mod 菜单数据。


### 设备日志（新）（2026-12-18）

管理端独立侧栏 Tab「设备日志（新）」（section `page-events_new`，脚本 `native_menu_device_log.js`）只读 native_menu 表，不读旧 auth_events / online_presence；旧「设备日志」不变。

- `GET /v1/admin/native-menu/devices?device_id=&account=&game_id=&identity=&from_at=&to_at=&page=&page_size=`：列表，一行 = 一个 game_id + device_id 的 native_menu_presence 快照。返回 `device_id`（打码）、`device_id_full`、`game_id`、`game_name`、`identity`（guest/account）、`wp_user_id`、`account_email`、`account_username`、`online`（last_seen_at 在 online_window_seconds 内）、`first_seen_at`、`last_seen_at`、`report_count`、`last_app_version(_code)`、`last_manifest_fingerprint`。`account` 精确匹配社区邮箱或用户名，社区库不可用 503；时间筛选按 `last_seen_at`。
- `GET /v1/admin/native-menu/devices/{device_id}`：详情 → 当前 presence 列表 + `daily`（native_menu_daily，最多 200 条，倒序）+ `versions`（native_menu_devices 按 version 汇总的该设备上报清单版本：version_label / fingerprint / status / app_version / device_report_count / device_first_reported_at / device_last_reported_at）。
- 没有 auth_events 的登录成功/失败事件时间线（新菜单接口未记录这类事件）；设备日志（新）是「设备 + 在线 + 清单版本」视图。

## 规则

- **游戏状态（整款游戏总开关）**：管理端「游戏列表（新）」的「游戏状态」列显示 `已开启` / `已停止` 标签，每行「操作 ▾」里提供「开启游戏 / 停止游戏」（`POST /v1/admin/native-menu/games/{game_id}/status`）。
  停止后该游戏**全部版本、全部功能**都不可用：entitlement / report 响应 `game_enabled=false` 且 `allowed=[]`；客户端所有功能项统一显示为「标题 + 描述 + 禁止使用」的只读行（`禁止使用` 按钮纯展示、不可点）。
  重新开启后恢复各版本原有审核状态与放行开关，不改写任何版本的 policies。
- **登录模式（账号登录）**：`native_menu_games.auth_mode` 两态：`off` 免登录（默认）/ `account` 账号登录（新菜单无卡密）。**2026-12-19 语义拆分**：`auth_mode` 只决定客户端未登录时是否锁功能；账号登录/注册/账号心跳对 `enabled=true` 的新菜单游戏始终开放（`off` 也可自愿登录社区账号），只有 `enabled=false`（停止游戏）才拒绝并撤销账号会话；旧 `games` 表的 `off/card/account` 规则不变。
  管理端「游戏列表（新）」的「登录模式」列显示 `免登录` / `账号登录`，每行「操作 ▾」里提供「设为账号登录 / 设为免登录」（`POST /v1/admin/native-menu/games/{game_id}/auth-mode`）。
  切到 `account` 后：客户端未登录账号时，该游戏全部非说明功能项一律禁止使用（与「停止游戏」同一套只读行框架派生）——控件隐藏且不可操作，行内按钮变为「登录解锁 ›」（点击直接打开登录窗口），标题旁显示「免费 · 需登录」角标，功能列表顶部显示登录提示条「登录社区即可使用所有功能，VIP免积分，普通用户免费领积分使用」+「立即登录 ›」（点击同样直接打开登录窗口）；未登录时已有开关/滑条值保持原值、仅不可操作。
  登录账号后解除登录门：仍按版本审核状态 + `allowed` 逐项放行 + 用户自己的开关生效；退出登录回到锁定态。
  与「停止游戏」叠加时**停止游戏优先**：整款游戏统一显示「禁止使用」（不可点，不显示登录提示条/登录解锁）。后台两个开关互相独立：`auth_mode` 不改变任何版本的 `allowed`，停止/开启游戏也不改写 `auth_mode`。
- **解锁方式（单选，2026-12-18）**：每个功能（功能块内全部 member_keys 一起）单选 `free / vip / custom / points`。
  - `free`：仅受放行与登录模式控制。
  - `vip`：需要登录账号的有效会员等级达到所选等级（>= `vip_level`，等级来自社区 Zibll 当前启用的会员等级）；未启用/不存在的等级拒绝保存。非会员锁定，客户端角标「会员专属」、按钮「会员专属」纯提示。
  - `custom`：按社区邮箱绑定账号（保存时逐个在 wp_users 按邮箱解析 wp_user_id，未找到拒绝）；一个功能可绑多个账号，支持整版本批量绑同一批。命中的账号可用，其他账号锁定（角标/按钮「定制专属」纯提示）。
  - `points`：按积分解锁；`points_mode=day` 24 小时（到期可再次购买）、`permanent` 永久（与账号绑定跨设备有效）。VIP 会员（vip_level >= 1）免费使用该功能（不扣积分），普通用户需积分解锁。客户端角标格式「X 积分/24小时」「X 积分/永久」，按钮「积分解锁 ›」点击弹确认框后调用 points-unlock。
  - 三种非免费规则都要求先登录账号：未登录时仍统一显示「登录解锁 ›」与登录提示条，角标按功能规则显示 会员专属 / 定制专属 / 积分与时效（免费功能在账号登录模式下显示「免费 · 需登录」）。
  - 登录后未满足规则且功能已放行：显示对应锁定行（控件隐藏不可操作，已保存的开关/滑条值保留）；点「会员专属」「定制专属」只弹提示「该功能为会员专属」「该功能为定制专属」。
  - 后台在已发布版本取消某功能的放行勾选：客户端与停止游戏相同样式显示「禁止使用」只读行（不置灰、不可点、无角标），不再只是变灰。
  - 版本本身不可用（待审核 / 审核未通过 / 已停用）：客户端同样采用类似停止游戏的只读行（隐藏控件、不可操作），右侧提示「版本停用」（其余状态为「审核未通过」/「等待后台审核」），左上角角标显示「当前不可用」；竖屏角标同样位于卡片左上角独立一行。
  - 客户端角标：竖屏（单列卡片）位于卡片左上角独立一行，标题和描述占满宽度；横屏保持标题后内联。
  - 后台版本审核详情的功能表列：放行（勾选）→ 功能（名称 + key，多 key 显示包含关系）→ 描述 → 解锁方式 → 操作（配置按钮 + 变化标签），固定表格布局不横向滚动。
  - **优先级**：停止游戏 / 后台取消放行（禁止使用）> 版本不可用（版本停用）> 未登录（登录解锁）> 解锁规则（会员/定制/积分锁定）> 可用。
  - 积分/通用确认弹窗为纯文字圆角卡片，无顶部图标、无全屏矩形黑色遮罩（只有圆角卡片本身）。
  - 新版本上报时，同 key 且定义未变的功能沿用上一已发布版本的解锁方式、VIP 等级/积分配置及定制账号绑定；新功能默认 free。
  - 版本详情只展示「使用人数」（上报该版本的设备数），不再展示上报次数与设备列表。
- **审核状态机**：pending（待审核）/ approved（已发布）/ rejected（已拒绝）/ retired（已停用）。
- **审核通过 ≠ 全部开启**：每个功能有独立放行开关；新功能默认 false。同一 key 且
  定义指纹（type / actionId / 范围 / options / default 等；不含 label/description 文案）
  与上一已发布版本相同 → 沿用原开关；定义变了视为新功能，默认 false。
- **多版本并行**：同一游戏可同时有多份 approved 清单（旧版 5 项、新版 3 项互不覆盖）。
  客户端按自己上报的指纹取授权；旧版本不被新版本修改，需要淘汰时单独 retired。
- **diff 基线**：与该游戏最近一份已发布版本（approved，排除自己）比较；
  added / removed / renamed / changed（定义变化）/ copy_changed / unchanged。
- **历史不改写**：已上报的版本内容（manifest_json/fingerprint）不可变，只能审核/放行/停用。
- **公开上报限流**：按 IP 600 次/分钟内存计数；判定不通过只返回 429，不影响合法客户端。
- **边界**：本模块不做游戏玩法授权校验，只负责按清单版本的门控数据。

## 回归

```bash
cd auth-server
python -m unittest tests.test_native_menu_review -v
python -m unittest tests.test_admin_ui_wiring -v
```
