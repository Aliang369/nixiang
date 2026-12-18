# 星光魔法验证 · 对接文档

Base URL：`http://<服务器IP>:8000`  
交互式文档：`/docs`

统一响应：

```json
{ "ok": true, "message": "登录成功", "data": { } }
```

错误时 `ok=false`，HTTP 状态码非 2xx。

---

## 客户端接口

### 1. 登录 `POST /v1/auth/login`

```json
{
  "card_key": "SG-XXXX-XXXX-XXXX-XXXX",
  "game_id": "starry_self",
  "device_id": "v5 设备唯一ID",
  "legacy_device_ids": ["旧 v4/v3 设备ID"]
}
```

`legacy_device_ids` 可选，仅用于 v4 → v5 自动迁移。服务端只有当任一候选命中
该卡已绑定的设备（`card_devices`）时，才认定为「同一台机器换了号」并原位换号，
否则按新设备处理；名额已满则返回 403「卡密绑定设备已达上限（N 台），请先在原设备解绑或联系管理员」。
迁移成功后旧 ID 会保存在 `card_keys.legacy_device_ids`，供过渡期旧客户端继续登录。

设备绑定（2026-10-31 一码多设备）：一张卡最多 `max_devices` 台（`0`=不限）；
绑定关系存 `card_devices`，`card_keys.device_id` 只是「首绑设备」兼容字段，
客户端仍按 `card.device_bound` / `card.can_unbind` 判断即可。

成功 `data`：

- `token`：会话令牌
- `expires_at`：会话过期时间（7 天；每次冷启动对账自动续期）
- `offline_cache_seconds`：grant 短票 TTL = 离线宽限秒数（现值 86400=1 天）
- `card`：卡密公开状态（到期、次数、可否解绑等）
- `bootstrap`：公告 / 功能开关 / Toast 文案
- `grant`：**授权短票**（HMAC；客户端 Java/Native 验签后才放行游戏功能）

短票说明（最简操作 + 改代码指引）：[GRANT_AUTH.md](./GRANT_AUTH.md)

规则摘要：

- 单设备绑定；已绑其他设备且未命中合法 legacy 候选则拒绝
- **显式设置的 `expire_at` 优先**（2026-11-12）：只有到期时间为空时才按卡种默认时长从"激活时刻"计算；后台手设的到期时间、已延期、已过期的卡都不会被首次激活覆盖（不自动续期）。永久/次数卡默认不产生到期时间（null）；若后台显式给它们设了到期时间，该值同样优先保留、不会被改为 null
- `max_uses > 0` 或 `duration_type=count`：**每次登录扣 1 次**
- `scope=global` 可用于任意 `game_id`；`scope=game` 仅匹配卡上的 `game_id`

### 1b. 社区账号登录 `POST /v1/auth/account-login`（2026-12-01 新增）

旧 `games` 表只对 `auth_mode=account` 的游戏开放；新 mod 菜单游戏在 `native_menu_games.enabled=true` 时无论 `auth_mode=off/account` 均开放（`auth_mode` 只控制客户端功能是否要求登录，账号身份能力与它解耦，2026-12-19）。
账号是社区站（WordPress）的用户，服务端回头查 `wp_users` / `wp_usermeta` / `wp_options` 三张表。

```json
{
  "username": "社区登录名或邮箱",
  "password": "明文口令（只在内存里参与 WP 预哈希校验，不落库不落日志）",
  "game_id": "starry_self",
  "device_id": "v5 设备唯一ID"
}
```

请求字段（全部必填）：`username` 1–96 字（登录名或邮箱，邮箱不区分大小写）、
`password` 1–128 字、`game_id` 1–64、`device_id` 4–128（形态非法 → 400）。
与 `/v1/auth/login` 共用同一份限流桶：换入口不能绕过试错次数。

成功 `data`（结构对齐卡密登录：`card` 固定为 `null`，账号信息在 `account`）：

| 字段 | 说明 |
|---|---|
| `token` | 会话令牌（心跳/在线/登出都用它；与本次 `device_id` 绑定） |
| `expires_at` | 会话过期时间（ISO，UTC） |
| `offline_cache_seconds` | 同上，离线宽限秒数 |
| `card` | 恒为 `null`（账号登录没有卡密） |
| `account.wp_user_id` | 社区用户 ID |
| `account.username` | 社区登录名 |
| `account.display_name` | 社区显示名（空则回退登录名） |
| `account.email` | 社区账号邮箱（用于登录后页面展示） |
| `account.points` | 社区积分，取自 WP `usermeta.points`，无则 0 |
| `account.avatar_url` | 社区头像 URL：`custom_avatar` → `avatar_external` → `avatar_default_img`；当前社区未开放上传且未配置外部头像源，实际返回站点默认头像 |
| `account.vip_level` | VIP 等级，0 = 无 VIP（等级关闭/已过期/未配置都算 0） |
| `account.vip_name` | VIP 等级名（取自 Zibll 主题配置），无 VIP 时为 `null` |
| `account.vip_exp_date` | 到期时间原样回传（便于客户端显示「已过期」），无则 `null` |
| `bootstrap` | 同 `/v1/bootstrap` 的返回体 |
| `grant2` | v2 授权票（同卡密登录；客户端 Java/Native 验签后才放行） |

失败口径：

| 状态码 | 场景 | 客户端动作 |
|---|---|---|
| 401 | 账号不存在 / 口令错（**响应体完全一致**，防枚举） | 提示「用户名或密码错误」，留在登录页 |
| 403 | 旧游戏未开启账号模式，或新菜单游戏未登记/已停用（`enabled=false`） | 隐藏或提示不可用 |
| 503 | 社区库不可用（fail closed） | 提示稍后重试；**不要**当成凭证错误 |
| 400 | `device_id` 形态非法 | 重新生成设备号 |
| 422 | 字段缺失/超长（敏感字段的提示固定为 `invalid`，不回显任何值） | 按提示改正 |

设备口径：**不绑定设备指纹**（不写 `card_devices`、不做换机判定），但 `token` 与本次
`device_id` 绑定，换机必须重新登录；单设备在线由「新登录撤销该账号全部旧会话」保证，
被顶掉的旧会话心跳返回 401（原因 `kicked`）。

### 1c. 发送注册邮箱验证码 `POST /v1/auth/send-code`（2026-12-17 新增）

原生注册第一步：向 QQ 邮箱发送 6 位验证码（5 分钟有效，只存 HMAC 哈希；60 秒冷却，同 IP 10 分钟最多 20 次）。

```json
{ "email": "123456@qq.com" }
```

成功：`{"ok":true,"message":"验证码已发送，5 分钟内有效","data":{"email":"...","expires_in":300}}`

失败：400（非 QQ 邮箱 / 邮箱已注册）、429（发送过于频繁）、503（邮件服务或社区库不可用）。发信复用 WordPress `wp_mail` 与 Zibll 的 QQ SMTP 配置。

### 1d. 原生注册 `POST /v1/auth/register`（2026-12-17 新增）

```json
{
  "username": "社区用户名",
  "email": "123456@qq.com",
  "code": "6位邮箱验证码",
  "password": "明文口令（仅内存参与 WordPress 创建账号，绝不落盘）",
  "game_id": "starry_self",
  "device_id": "dev_..."
}
```

规则与客户端 `AccountRules` 一致：用户名 2–18 字（不能含引号/尖括号/`&`/反斜杠，不能是邮箱或手机号）；密码 6–128 位，不限制字符类型/复杂度（与 WordPress 社区站 Zibll 的至少 6 位口径一致）；邮箱仅 `@qq.com`；验证码 6 位数字、单码最多试 5 次。

流程：校验允许账号身份的启用游戏（旧游戏 `auth_mode=account`；新菜单游戏 `enabled=true`，不限 `auth_mode`）→ 校验验证码 → 调用 WordPress `wp_create_user`（由 WordPress 自己哈希口令并触发 Zibll 注册钩子，含注册赠送积分 20）→ 验证码标为已用 → 自动调用 `login_account` 返回与 `account-login` 相同的 `data`（token / grant2 / bootstrap / account）。

失败：400（表单规则、验证码错误/过期/频率限制、用户名或邮箱已注册）、403（旧游戏未开启账号模式，或新菜单游戏未登记/已停用）、503（社区服务或发信不可用）、422（字段缺失/超长）。

### 2. 心跳 `POST /v1/auth/heartbeat`

```json
{
  "token": "...",
  "game_id": "starry_self",
  "device_id": "..."
}
```

用于会话续期（+7 天）、卡密状态对账，并下发新的 `grant`。
**2026-09-06 起不再周期调用**：客户端改为冷启动（进程启动后）调用一次；网络失败有界重试后放弃，功能放行不受影响（native 会话本地永不过期）。硬失败（封禁/删除/过期/解绑）→ 冷启动时踢回登录。
**2026-11-23 起**：在线统计另走 `POST /v1/presence`（5 分钟一次，游客也发）；
本接口仍只做冷启动对账，两者互不替代。

### 2b. 在线心跳 `POST /v1/presence`（2026-11-23 新增）

```json
{
  "game_id": "starry_self",
  "device_id": "dev_...",
  "token": "可空：游客留空/不传",
  "client_version": "3.11",
  "client_version_code": 42,
  "cert_sha256": "APK 签名证书 SHA-256（小写 hex）"
}
```

用途：**只刷新在线统计**，5 分钟一次，游客与卡密共用。不会签发任何票、不影响功能与授权。

- 不带 token 或 token 无效 ⇒ 按游客记录（`identity=guest`，不写卡关联）；
- 带合法 token 且设备/游戏一致 ⇒ 顺带写认证事实（`identity=card`）；
- 可疑上报（设备号形态非法 / 证书不在白名单 / 版本过低 / IP 突发）**直接丢弃**：
  返回仍为 200 且 `data.counted=false`，客户端**不得**据此拦截任何功能；
- 未登记的 `game_id` 同样 `counted=false`。

返回：`{"ok":true,"data":{"counted":true,"identity":"guest|card"}}`

判定与留档口径见 [STATS_DEFINITION.md](./STATS_DEFINITION.md)。

### 3. 解绑 `POST /v1/auth/unbind`

```json
{
  "card_key": "...",
  "device_id": "当前绑定设备ID"
}
```

**2026-11-10 起解绑完全不扣时间**（原「非首次扣 3 天」已下线）：不限次数、不扣有效期、不改卡状态；只解除本机绑定（同卡其它设备照常在线）。
仅当前绑定设备可解绑（403 保护）；管理员强制解绑（`force_unbind`）一直是整卡操作、不扣时间。

### 4. 启动配置 `GET /v1/bootstrap?game_id=starry_self&device_id=...`

未登录也可拉公告等公开配置。建议带 `device_id`（关卡密时才能发 open 短票）。

响应额外字段：

- `startup_toasts`：开屏 Toast 队列（`[{content,type}]`，按排序依次弹出；空则启动不弹）
- `auth_mode`：**权威登录模式三态**（2026-12-01）：`off` 免登录（默认）/ `card` 卡密 /
  `account` 社区账号。未在后台注册的 `game_id` 一律返回 `off`。新客户端以本字段为准。
- `card_auth_enabled`：**派生兼容字段**，恒等于 `auth_mode == "card"`（老客户端仍读它：
  `false` 时隐藏卡密入口）。它不可写、不要再用它推断登录方式。
  **2026-11-23 起后台新建游戏默认免登录（`off` / `false`）**，需卡密的显式开启。
- `menu_enabled`：游戏是否启用；**未在后台注册的 `game_id` 一律返回 `false`**
- `offline_cache_seconds`：离线缓存建议秒数（当前 86400，断网 1 天内仍可玩）
- `grant2`：v2 授权票，仅当 `auth_mode=off`（免登录）、游戏已注册且带 `device_id` 时下发；
  未注册 `game_id` **不签票**（客户端无票即锁死全部功能）；`card` / `account` 模式不下发——
  必须先登录，票在登录响应里
- `features`：后台已登记的功能开关；**只有登记且 `enabled=true` 的位进入票内掩码**，
  未登记位与停用位一律 0（后台一条记录都没有 ⇒ 掩码 0，票无效）

`announcements[]`（客户端公告卡，按 `sort_order` 升序、`id` 降序）：

| 字段 | 说明 |
|---|---|
| `title` / `content` | 标题 / 正文 |
| `popup_mode` | `every_open` 每次打开；`once_device` 本机一次（客户端本地记已读） |
| `action_url` / `action_label` | 跳转按钮：`action_url` 非空才显示；文案空 = `立即前往` |
| `exit_enabled` / `exit_label` | 「关闭程序」按钮：默认 `false`；文案空 = `退出游戏`；点击直接结束进程且**不写已读**（每次启动都会再提醒） |
| `close_label` | 「关闭弹窗进游戏」文案；空 = 无链接 `我知道了`、有链接 `关闭` |

按钮顺序固定：关闭程序 → 跳转 → 关闭进游戏。三者都不配且无链接 ⇒ 单个「我知道了」。
新字段对旧客户端是纯增量（旧包忽略，行为不变）。

---

## 管理端接口

均需 Header：`Authorization: Bearer <admin_token>`（登录接口除外）。

| 方法 | 路径 | 说明 |
|------|------|------|
| POST | `/v1/admin/login` | 管理员登录 |
| GET | `/v1/admin/dashboard` | 看板 |
| GET/POST/PATCH | `/v1/admin/games` | 游戏 |
| GET/POST/PATCH/DELETE | `/v1/admin/cards` | 卡密 |
| GET/POST/PATCH/DELETE | `/v1/admin/announcements` | 公告 |
| GET/POST/PATCH/DELETE | `/v1/admin/features` | 功能门控 |
| GET/POST/PATCH/DELETE | `/v1/admin/toasts` | Toast |

### 生成卡密 `POST /v1/admin/cards`

```json
{
  "count": 10,
  "scope": "game",
  "game_id": "starry_self",
  "duration_type": "day",
  "max_uses": 0,
  "note": "测试批次",
  "prefix": "SG"
}
```

`duration_type`：`hour|day|month|year|permanent|count`  
次数卡必须 `max_uses > 0`。
`max_devices`（新）：设备上限，`1`=一机一码（默认）、`N`=最多 N 台、`0`=不限台数。
满员后新设备登录被拒，不会顶替已绑定设备。

### 修改卡密 `PATCH /v1/admin/cards/{id}`

可改 `expire_at`、`status`、`max_uses`、`used_count`、`max_devices` 等。
到期时间的改动会记入审计：`detail` 里带 `到期=<旧>-><新>`（ISO 秒、UTC），清除记 `->无`；未提交该字段则不记。
批量 `POST /v1/admin/cards/batch` 的 `extend_days` 只接受有限非负数（0 表示只改状态不动时间）。
`force_unbind: true` **整卡**清除全部设备绑定（后台操作一律整卡）。
`max_devices` 改小只拦「新设备登录」，不主动踢已绑定设备——要立刻收回用 `force_unbind`。

### 列表筛选 `GET /v1/admin/cards`

`q` / `status` / `scope` / `game_id` / `duration_type` / `bound` / `page` / `page_size`。
`duration_type` 支持 `hour|day|month|year|permanent|count`（2026-10-31 新增）。
每行额外返回 `devices`（绑定设备列表：`device_id` / `bound_at` / `last_seen_at`）、`device_count`、`max_devices`。

---

## 原生菜单上报与审核（独立模块，2026-12-17）

完整说明见 [NATIVE_MENU_REVIEW.md](./NATIVE_MENU_REVIEW.md)。客户端用 `POST /v1/native-menu/report`
上报清单快照并用 `GET /v1/native-menu/entitlement?game_id=&fingerprint=` 取按版本放行；
管理端独立路径 `/v1/admin/native-menu/*`（overview / dashboard / devices / games / pending / versions / approve / reject / retire / policies / restore / status / auth-mode / vip-levels / rules / point-logs）。登录模式两态（off 免登录 / account 账号登录，无卡密）由 `POST /v1/admin/native-menu/games/{game_id}/auth-mode` 切换，并经 report/entitlement 响应的 `auth_mode` 下发；`auth_mode` 只控制功能是否要求登录，账号登录/注册/账号心跳对所有 `enabled=true` 的新菜单游戏开放（2026-12-19）。功能解锁方式（free / vip / custom / points）由 `POST /v1/admin/native-menu/versions/{id}/rules` 配置，经 `feature_rules` 下发；登录账号解锁状态 `POST /v1/native-menu/account-access`，积分解锁购买 `POST /v1/native-menu/points-unlock`（扣社区积分 + 本地日志）；使用条款文案/邮箱由后台设置接口 `GET/POST /v1/admin/native-menu/terms` 维护，客户端从 `GET /v1/native-menu/terms` 获取。
新 mod 菜单开屏 Toast：`GET /v1/native-menu/startup-toasts?game_id=` → `data.startup_toasts`（与 `/v1/bootstrap` 的 startup_toasts 同源同口径）。
此模块与旧的菜单模板、游戏列表、feature_flags 完全隔离。

## 客户端建议流程

1. 冷启动 → 一次性对账（`/v1/auth/heartbeat`）：成功则续票+刷新状态；网络失败有界重试后放弃
2. 权威硬拒（封禁/删除/过期/解绑）→ 踢回登录；网络失败不影响已登录功能（会话本地不过期）
3. 登录成功 → 按 `bootstrap.features` 过滤功能开关  
4. Toast 文案优先用 `bootstrap.toasts[key].content`  

`device_id` 建议：首次生成 UUID 写入本地，不要只用易变字段。
