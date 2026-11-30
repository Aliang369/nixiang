# 社区账号登录（auth_mode=account）现行实现

> 生效日期：2026-12-01 ｜ 代码范围：`mod菜单/starry-mod-menu/auth-server/**` + `app/src/main/java/com/starry/magic/menu/**`
> 接口契约与字段表见 [`auth-server/docs/API.md` §1b / §4](../auth-server/docs/API.md)；上线操作见
> [`auth-server/scripts/ops/README.md`](../auth-server/scripts/ops/README.md)「账号登录上线前置（auth_mode=account）」。

## 1. 能力边界

菜单的登录方式由**一个权威字段**决定，三态互斥：

| `games.auth_mode` | 客户端行为 | 授权票 |
|---|---|---|
| `off`（默认） | 不显示登录区，拉 bootstrap 即放行功能 | `grant2` 由 bootstrap 下发 |
| `card` | 卡密登录区 | 登录响应下发 |
| `account` | 社区账号（WordPress 用户）登录区 + 注册按钮 | 登录响应下发 |

本次只增加「社区账号登录 / 注册按钮 / 三态开关」三项，未改动卡密、公告、功能门控的任何既有行为。

## 2. 服务端链路

`POST /v1/auth/account-login`（`app/routers/client.py` → `app/services/auth_service.py:login_account`）：

1. **模式校验**：查 `games`，`game.enabled` 为假或 `game_auth_mode(game) != "account"` ⇒ 403
   `ACCOUNT_AUTH_DISABLED`（未注册 / 未启用 / 非账号模式一律同一口径，不暴露游戏是否存在）。
2. **限流**：与 `/v1/auth/login` **共用同一份 IP 限流桶**，换个入口不能绕过试错次数。
3. **口令校验**（`app/services/wp_auth.py`，**对社区库只有 SELECT**）：
   - `SELECT ID, user_login, user_email, display_name FROM wp_users WHERE user_login=%s OR user_email=%s LIMIT 1`
     （邮箱比对走小写；`_fetch_user` 单条 SQL 覆盖登录名与邮箱两种输入）。
   - 账号不存在时仍执行一次 `bcrypt.checkpw`（对 `dummy_hash()` 的固定串），使「无此账号」与
     「密码错」的耗时与响应体都一致。
   - WP 7.x 口令格式 `$wp$2y$…`：先做预哈希 `base64(hmac_sha384(password, "wp-sha384"))`，再拿结果做
     bcrypt 校验（`wp_check_password`）；格式不认识直接 False，不抛异常。
   - 口令只在内存里参与上述计算：不写库、不打日志、不进 `auth_events.detail`（detail 只记 `wp#<id>`）。
4. **VIP 结论**：`get_vip_info(uid)` 读 `wp_usermeta` 的 VIP metas 与 `wp_options.zibll_options`
   （Zibll 主题的等级名/等级配置），结论按 `WP_PREFIX` + 300 s 进程内缓存；等级关闭 / 已过期 /
   未配置一律算 0（普通用户）。
5. **会话**：撤销该账号全部旧会话 + 同设备同游戏的旧会话，新建 `session_tokens` 行
   （`card_id=NULL`、`wp_user_id=uid`），写 `online_presence`（`identity=account`），
   再签 `grant2`、最后落库；签票失败整体回滚，不留半个会话。
6. **失败口径**：401 `ACCOUNT_BAD_CREDENTIALS`（账号不存在 / 口令错，**响应体逐字节一致**）／
   403 `ACCOUNT_AUTH_DISABLED`／503 `ACCOUNT_UNAVAILABLE`（社区库不可达，fail closed，
   不误判成凭证错误）／400 设备号形态非法／422 字段缺失或超长。

社区库连接串由星光库连接串派生（`derive_wp_db_url`）：同主机同账号，只替换 database 段。

## 3. 三态互斥的实现

- `games.auth_mode`（`String(8)`，默认 `off`）是**唯一权威列**；`game_auth_mode()` 兼容旧行：
  列值不在三态内时按 `card_auth_enabled` 兜底派生。
- `games.card_auth_enabled` 降级为**只读派生字段**（= `auth_mode=="card"`），老后台/老客户端仍读它：
  - 读：`Game.card_auth_enabled` property。
  - 写：property setter 写 `True`→`card`；写 `False` 仅在当前是 `card` 时降为 `off`（**不误伤 `account`**）。
  - **bulk update 被显式拦死**：类级属性用 `_DerivedProperty._bulk_update_tuples` 抛 `TypeError`——
    否则 `db.query(Game).update({"card_auth_enabled": True})` 会把布尔写进 `auth_mode` 变成 `'1'`。
    批量改登录模式必须写 `{Game.auth_mode: card_auth_enabled_case(True)}` 的 CASE。
- 后台 `PATCH /v1/admin/games/{id}`：显式传 `auth_mode` 即以它为准；只有老前端传 `card_auth_enabled`
  时才按 `true→card`/`false→off` 兼容。列表/筛选同样以 `auth_mode` 为准，响应里两个字段一起给。
- 启动期补列：老库缺 `games.auth_mode` 时自动 `ALTER` 加列并按 `card_auth_enabled` 回填
  （生产实测：`card=1` / `off=33`）。`BootstrapResponse.auth_mode` 对外下发三态，
  `card_auth_enabled` 恒等于 `auth_mode=="card"`。

## 4. 设备口径

- **不绑定设备指纹**：账号登录不写 `card_devices`，不做换机判定（卡密那套绑定/解绑对它不适用）。
- `token` 与本次 `device_id` 绑定：心跳校验设备号，token 被复制到别的机器上直接 401。
- **单设备在线（顶号）**：新登录先撤销该账号全部旧会话 ⇒ 旧设备下一次心跳 401
  「账号已在其他设备登录」（原因 `kicked`），客户端据此清本地会话、回登录页。
- 事件与在线表都带 `identity=account` 与 `wp_user_id`，设备日志/看板不会把账号用户算成卡密或游客。

## 5. 客户端登录区结构

`NativeMenuController` 的账号 Tab 分「登录前 / 登录后」两块，由 `refreshAuthStatus()` 按
`Preferences.getAuthMode()` 三态切换：

```
accountLoginBox（sessionOk=false 时可见）
├─ accountLoginCardBox      仅 card 模式：卡密输入 + 登录
└─ accountLoginAccountBox   仅 account 模式：
   ├─ 标题「账号登录」
   ├─ accountUserInput      「账号 / 邮箱」
   ├─ accountPassInput      「密码」（applyPasswordField：密文 + 禁自动填充）
   ├─ accountLoginBtn       「登录」→ doAccountLogin()
   └─ 注册按钮               openExternalUrl("https://xgmfyx.cn")

accountMainBox（sessionOk=true 时可见）
├─ accountMainCardBox       仅 card 模式：账号时间 / 剩余次数 / 设备解绑
├─ accountMainAccountBox    仅 account 模式：用户名 / 会员等级 / 账号时间
└─ 退出登录
```

- `doAccountLogin()` → `POST /v1/auth/account-login`；与卡密登录同口径：必须拿到 v2 票且 native 验签
  通过才落盘成功；维护态（`menu_enabled=false`）只保留会话、不激活零掩码票。
- **密码不落盘**：口令只存在于 `doAccountLogin()` 的局部变量；成功后清空 `accountPassInput`，
  失败（`failAccountLogin`）也清空并恢复按钮。
- **会话缓存白名单**：`Preferences.saveAccountSession()` 落盘的账号信息经 `sanitizeAccountJson()`
  只保留 `wp_user_id / username / display_name / vip_level / vip_name / vip_exp_date`，
  其余字段（含 `password`、`token` 之类）一律丢弃。
- 三态读取：`Preferences.getAuthMode()` 以 `auth_mode` 键为准，旧机无该键时按布尔
  `auth_card_required` 派生（`true→card`／`false→off`）；`setAuthMode()` 会把布尔键派生写回
  （`account` 也算「要登录」），供旧调用点兼容。

## 6. 生产 bug 与回归测试

- **故障**：`wp_auth.derive_wp_db_url` 用 `str(URL)` 渲染派生连接串，SQLAlchemy 默认把口令渲染成
  `***` ⇒ 拿 `***` 去连社区库 ⇒ 全线 1045。
- **修法**：改 `render_as_string(hide_password=False)`。口令只存在于内存中的连接串，该函数不打印、
  不落日志、不落盘。
- **回归测试**：`tests/test_account_login.py::test_derive_wp_db_url_keeps_password`（派生串里口令
  仍是原文、且能反解回原值）。同文件另覆盖：三态校验、401 响应体一致、顶号后旧 token 401、
  `auth_events` 带 `wp_user_id`/`identity=account`、`_safe_validation_errors` 不回显口令。

## 7. 上线步骤

命令与判据**只以** [`auth-server/scripts/ops/README.md`](../auth-server/scripts/ops/README.md) 为准，要点：

1. `add_account_columns.sql`（幂等：`games.auth_mode` 加列 + 回填，可重复执行）。
2. 社区库授权：`GRANT SELECT ON wp_59226015.{wp_users,wp_usermeta,wp_options}` 给
   `starlight_mod@localhost` 与 `starlight_mod@127.0.0.1`（只有 SELECT，无写权限）。
3. `deploy_api.sh` 部署代码并重建 api，`smoke_api.sh` 冒烟（`/health`、account-login 正/反例）。
4. 生产实测（2026-12-01，`auth.xgmfyx.cn`）：正确登录 ok；错误密码与不存在账号响应体逐字节一致；
   A 登录后 B 登录 ⇒ A 心跳 401「账号已在其他设备登录」；`auth_events` 带 `wp_user_id` 与
   `identity=account`；`online_presence` 两行 account。

## 8. 验收记录

- 客户端自测包 `starry_self`（versionCode 41，APK 868,718 B，签名 `CN=Android Debug`）装雷电模拟器
  （Android 14）→ `post_install_precheck` RC=0 → 用户实测账号登录成功、功能解锁、注册按钮跳转正常。
- 服务端侧记录到 `dev_dcb7f32a…` 两次 `bad_credentials` 与两次 `login_ok(wp#2)`，`identity=account`。
- 单测：`124` 项，唯一失败 `test_guest_stats.TrustJudgeTest.test_cert_whitelist` 与本功能无关
  （文件未改动，属历史遗留）。
