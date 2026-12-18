# auth-server ops（现行：宝塔 + systemd + MySQL）

> 2026-11-24 重整：Docker + Postgres + 自签证书时期的运维脚本（deploy/rollback/smoke/run_purge/run_redact
> + 一套 PG 语法 SQL）已整体归档到 `_legacy_docker/ops/`，**不要再执行**——它们同步的
> `nginx/starlight.conf`、`docker-compose.yml`、`Dockerfile` 在仓库里已不存在，第一条命令就会失败。
> 现行部署口径见 `docs/DEPLOY.md`（唯一权威）。

## 现行文件

| 文件 | 用途 | 是否写生产 |
|---|---|---|
| `deploy_api.sh` | 远端快照 → `tar + scp` 同步 app/ static/ → `chown www:www` + 权限规范 → `systemctl restart` → 回环 /health 轮询 | 是（需 lead 批准后执行） |
| `smoke_api.sh` | 部署后只读冒烟：回环 /health、/ 与 /docs 应 404、公网 /admin/ 200、无 token 401、/v1/ota 与 /v1/portal 应 404 | 否（几条 GET） |
| `sql/mysql_migrate_guest_stats_20261123.sql` | 游客统计列迁移（MySQL 5.7 手工执行；应用 ensure_schema 也会幂等补列） | 是（需批准） |

历史脚本与其 PG SQL：`../_legacy_docker/ops/`（含 rollback_api.sh / run_purge.sh / run_redact.sh / smoke_pg_activity.py）。

## 用法

```bash
cd auth-server/scripts/ops
./deploy_api.sh --dry-run                 # 打印命令清单，不连远端、零写操作
./deploy_api.sh                           # 发布（默认 REMOTE=bt，ROOT=/www/wwwroot/starlight-mod-auth；可从任意目录调用）
./deploy_api.sh --with-reqs               # requirements.txt 变更时用（远端 .venv/bin/pip install）
./smoke_api.sh                            # 部署后冒烟
```

可覆盖变量：`REMOTE` `ROOT` `SVC` `PORT` `OWNER` `PUBLIC_HEALTH`（deploy）、`BASE`（smoke）。

## 账号登录上线前置（auth_mode=account）

服务启动时 `ensure_schema()` 在 MySQL 上**只检测缺列/缺索引并打 warning，不做 DDL**：
`auth_events` 实测仅数千行（2026-12-01：3609 行）；结构变更统一前置到脚本是为了可重复执行、
发布窗口可控、避免启动期拿元数据锁。所以账号登录上线（以及任何结构变更）**先跑脚本、再部署**：

```bash
cd auth-server

# 1) 发布窗口内先执行（可重复执行，口令交互输入，别写进命令历史/脚本）
mysql -uroot -p starlight_mod < scripts/ops/add_account_columns.sql

# 2) 再部署代码并重启
bash scripts/ops/deploy_api.sh
```

`add_account_columns.sql` 覆盖：`auth_events` 的补列（result/reason/ip/.../wp_user_id）与
`ix_auth_events_wp_user_id`、`online_presence` 与 `session_tokens` 的 `wp_*` 列及索引、
`session_tokens.card_id` 放开非空。

**没跑脚本就上线会怎样**：服务照常启动，日志里各打一条 warning ——
`auth_events 缺少列 [...]：启动期跳过 DDL（统一走 ops 前置脚本），请由 ops 执行 ...`，
以及 `auth_events 缺少索引 ix_auth_events_wp_user_id：启动期不建（统一走 ops 前置脚本）`。
此时功能不报错，但按 `wp_user_id` 的账号归属查询会退化为全表扫描；补完脚本即恢复，无需重启。

`session_tokens` / `online_presence` 是小表，启动期仍会自动补列、补索引；只有 `auth_events` 不动。

## 铁律

1. **不碰** `.env` / `certs/` / `data/` / `keys/` / `backups/` / `*.db` / `.venv`；同步白名单只有 `app/`（+`static/`、`requirements.txt`）。
2. 不整目录上传、不带 `--delete`；远端其余文件保持原样。
3. 任何 DELETE/UPDATE 必须：先导出取证 → 事务 → 核行数 → 不符即 ROLLBACK（PG 时期脚本已归档，MySQL 侧需另行改写后再用）。
4. 不自动建定时任务；清理类脚本手动执行。
5. 回滚：`ssh <host> "cd /www/wwwroot/starlight-mod-auth && tar xzf backups/pre_<TS>/code.tar.gz && systemctl restart starlight-mod-auth"`。

## 状态

`deploy_api.sh` / `smoke_api.sh` 默认 `REMOTE=bt`（本机 SSH 别名指向生产 154.94.232.231；`starlight` 是旧 Docker 主机 47.100.216.101，勿用）。
2026-12-19 修复并实测：脚本自动切到 auth-server 根目录（从 `scripts/ops` 调用也可）；同步改用 `tar + scp`（Windows Git Bash 的 rsync 3.5.1 → 远端 3.2.8 会协议中断），发布后 health=200。
