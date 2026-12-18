import json
import logging
import uuid
from pathlib import Path

from fastapi import FastAPI, HTTPException, Request
from fastapi.exceptions import RequestValidationError
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import JSONResponse
from starlette.responses import Response
from fastapi.staticfiles import StaticFiles

from sqlalchemy import inspect as sa_inspect, text

from .config import get_settings
from .database import Base, SessionLocal, engine
from .models import AdminUser, CardDevice, FeatureFlag, Game
from .routers import admin, client, guard, native_menu, public
from .security import hash_password
from .services import guard_service
from .services.feature_sync import sync_game_features
from .services.menu_templates import resolve_template_id, seed_builtin_templates

log = logging.getLogger(__name__)

settings = get_settings()
app = FastAPI(
    title=settings.app_name,
    version="1.0.0",
    # 生产默认不暴露接口清单；本地调试可在 .env 设 ENABLE_DOCS=true
    docs_url="/docs" if settings.enable_docs else None,
    redoc_url="/redoc" if settings.enable_docs else None,
    openapi_url="/openapi.json" if settings.enable_docs else None,
)

origins = [o.strip() for o in settings.cors_origins.split(",") if o.strip()]
app.add_middleware(
    CORSMiddleware,
    allow_origins=origins if origins != ["*"] else ["*"],
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)


@app.middleware("http")
async def request_id_middleware(request: Request, call_next):
    """为每个请求生成服务端 request_id，并回写响应头，便于日志串联。

    不接受客户端自传的 X-Request-Id（可伪造），一律服务端生成。
    """
    rid = uuid.uuid4().hex[:32]
    request.state.request_id = rid
    response = await call_next(request)
    response.headers["X-Request-Id"] = rid
    return response


@app.exception_handler(RequestValidationError)
async def validation_exc_handler(request: Request, exc: RequestValidationError):
    """Pydantic 校验失败（缺字段/超长/格式不符）的唯一出口：留痕 + 脱敏回显。

    历史上这里注册过两个 RequestValidationError 处理器，Starlette 只保留最后一个，
    于是「审计留痕」被静默顶掉、而响应体直接回 exc.errors()。Pydantic v2 的 error 带
    input（请求原文，含明文口令）与 ctx，原样返回等于把密码回显给调用方（还会落日志/
    反代缓存），因此现在只回 loc/msg/type 三项。
    """
    from .services.events import record_failure_event

    db = SessionLocal()
    try:
        record_failure_event(
            db,
            "request_invalid",
            device_id=None,
            reason="validation_error",
            request=request,
        )
    except Exception:  # 审计失败不得影响错误响应
        db.rollback()
    finally:
        db.close()
    return JSONResponse(
        status_code=422,
        content={
            "ok": False,
            "message": _human_validation_message(exc),
            "data": _safe_validation_errors(exc),
        },
    )


@app.exception_handler(HTTPException)
async def http_exc_handler(_: Request, exc: HTTPException):
    detail = exc.detail
    if not isinstance(detail, str):
        detail = str(detail)
    return JSONResponse(
        status_code=exc.status_code,
        content={"ok": False, "message": detail, "data": None},
    )


# 请求参数中文名映射：422 提示给玩家/管理员看，必须能看懂
_FIELD_LABELS = {
    "card_key": "账号", "game_id": "游戏", "device_id": "设备标识",
    "token": "会话", "username": "用户名", "password": "密码",
    "key_code": "卡密", "count": "数量", "prefix": "前缀",
    "title": "标题", "content": "内容", "note": "备注",
    "start_at": "开始时间", "end_at": "结束时间", "expire_at": "到期时间",
    "feat_num": "功能编号", "name": "名称", "template_id": "模板ID",
    "scope": "范围", "menu_template": "菜单模板", "action": "动作",
    "max_uses": "次数上限", "used_count": "已用次数", "status": "状态",
}


def _human_validation_message(exc: RequestValidationError) -> str:
    parts = []
    for err in exc.errors()[:3]:
        loc = [str(x) for x in err.get("loc", ()) if x != "body"]
        field = loc[-1] if loc else ""
        label = _FIELD_LABELS.get(field, field or "参数")
        etype = err.get("type", "")
        ctx = err.get("ctx") or {}
        if etype == "missing":
            parts.append(f"缺少{label}")
        elif etype == "string_too_short":
            min_len = ctx.get("min_length")
            parts.append(f"{label}不能为空" if min_len == 1 else f"{label}至少{min_len}位")
        elif etype == "string_too_long":
            parts.append(f"{label}最多{ctx.get('max_length', '?')}位")
        elif etype in ("int_parsing", "float_parsing", "int_from_float"):
            parts.append(f"{label}须为数字")
        elif etype == "string_pattern_mismatch":
            parts.append(f"{label}格式不正确")
        else:
            parts.append(f"{label}参数不正确")
    return "参数错误：" + "；".join(parts) if parts else "参数校验失败"


# 口令/凭证字段：值绝不允许出现在任何响应里
_SENSITIVE_LOC = {
    "password", "old_password", "new_password", "card_key", "key_code", "token",
}


def _safe_validation_errors(exc: RequestValidationError) -> list[dict]:
    """校验错误脱敏：只回 loc/msg/type。

    input 是请求原文（含明文口令）、ctx 可能含自定义校验器塞进去的值/异常对象，
    两者一律丢弃（丢掉 input 已经足够，不需要再从消息里抠子串）。

    敏感字段（口令/卡密/会话）的 msg 一律固定写成 'invalid'，不做子串替换：
    Pydantic 的默认提示形如「String should have at most 128 characters」，本身不含原值，
    替换既没收益、又容易把字段名一起吃掉；固定文案保证无论上游怎么拼都不回显任何值。
    其它字段保留原 msg（前端要按它给玩家看「哪里错了」）。
    """
    out: list[dict] = []
    for err in exc.errors()[:5]:
        loc = [str(x) for x in err.get("loc", ()) if x not in ("body", "query", "path")]
        msg = str(err.get("msg", ""))
        if loc and loc[-1].lower() in _SENSITIVE_LOC:
            msg = "invalid"
        out.append({"loc": loc, "msg": msg, "type": str(err.get("type", ""))})
    return out


@app.exception_handler(Exception)
async def unhandled(_: Request, exc: Exception):
    msg = str(exc) if exc else "服务器内部错误"
    if msg and not any("\u4e00" <= ch <= "\u9fff" for ch in msg):
        msg = "服务器内部错误"
    return JSONResponse(status_code=500, content={"ok": False, "message": msg, "data": None})


# ---------------------------------------------------------------- 老库结构迁移


def _sqlite_relax_session_card_id(conn) -> None:
    """SQLite：把 session_tokens.card_id 从 NOT NULL 放开（账号会话没有卡密）。

    SQLite 改不了列约束，只能走标准表重建：CREATE ..._new → INSERT SELECT →
    DROP 旧表 → RENAME → 重建索引。只在「确实还是 NOT NULL」且「本表无外键、
    也没有别的表引用它」时执行；老库若真带外键，重建会破坏引用，宁可跳过。
    """
    rows = conn.execute(text("PRAGMA table_info(session_tokens)")).fetchall()
    cols = {str(r[1]).lower(): r for r in rows}
    card = cols.get("card_id")
    if card is None or not int(card[3] or 0):
        return  # 列不存在（新库由 create_all 建好）或已经是可空
    if conn.execute(text("PRAGMA foreign_key_list(session_tokens)")).fetchall():
        log.warning("session_tokens 自身带外键，跳过 card_id 放开（SQLite 重建会破坏引用）")
        return
    for (name,) in conn.execute(
        text("SELECT name FROM sqlite_master WHERE type='table'")
    ).fetchall():
        name = str(name)
        if name.startswith("sqlite_") or name == "session_tokens":
            continue
        fks = conn.execute(text('PRAGMA foreign_key_list("%s")' % name)).fetchall()
        if any(str(fk[2]).lower() == "session_tokens" for fk in fks):
            log.warning("表 %s 外键引用 session_tokens，跳过 card_id 放开", name)
            return

    # 索引 DDL 先抄下来：DROP 旧表会连索引一起删掉
    index_sql = [
        str(r[0])
        for r in conn.execute(
            text(
                "SELECT sql FROM sqlite_master WHERE type='index' "
                "AND tbl_name='session_tokens' AND sql IS NOT NULL"
            )
        ).fetchall()
    ]
    defs: list[str] = []
    for r in rows:
        name, ctype = str(r[1]), r[2]
        notnull, dflt, pk = int(r[3] or 0), r[4], int(r[5] or 0)
        parts = ['"%s"' % name, str(ctype or "")]
        if pk:
            parts.append("PRIMARY KEY")
        elif notnull and name.lower() != "card_id":
            parts.append("NOT NULL")
        if dflt is not None:
            parts.append("DEFAULT %s" % dflt)
        defs.append(" ".join(x for x in parts if x))
    names = ", ".join('"%s"' % str(r[1]) for r in rows)

    conn.execute(text("PRAGMA foreign_keys=OFF"))
    conn.execute(text("DROP TABLE IF EXISTS session_tokens_new"))
    conn.execute(text("CREATE TABLE session_tokens_new (%s)" % ", ".join(defs)))
    conn.execute(
        text("INSERT INTO session_tokens_new (%s) SELECT %s FROM session_tokens" % (names, names))
    )
    conn.execute(text("DROP TABLE session_tokens"))
    conn.execute(text("ALTER TABLE session_tokens_new RENAME TO session_tokens"))
    for sql in index_sql:
        conn.execute(text(sql))
    conn.execute(text("PRAGMA foreign_keys=ON"))
    log.info("session_tokens.card_id 已放开非空（SQLite 表重建完成）")


# 按 wp_user_id 的归属查询（会话/在线行/事件）必须走索引
_ACCOUNT_INDEXES = (
    ("session_tokens", "ix_session_tokens_wp_user_id", "wp_user_id"),
    ("online_presence", "ix_online_presence_wp_user_id", "wp_user_id"),
    ("auth_events", "ix_auth_events_wp_user_id", "wp_user_id"),
)

# 启动期**不建索引**的表：auth_events 的索引与补列统一由 ops 前置脚本
# add_account_columns.sql 执行（可重复、发布窗口可控、避免每次启动拿元数据锁），
# 启动期只检测缺索引并告警。小表（会话/在线）启动期照旧自动补。
_LARGE_INDEX_TABLES = {"auth_events"}

# auth_events 的补列清单（MySQL 方言 DDL）。启动期不再执行，只用来检测 + 对照 ops 脚本：
# auth_events 的加列与索引一律走部署前置步骤 add_account_columns.sql（统一、可重复、
# 不拿元数据锁），启动期只检测缺列并告警。
_AUTH_EVENT_COLS_MYSQL = (
    ("result", "VARCHAR(8) NULL"),
    ("reason", "VARCHAR(32) NULL"),
    ("ip", "VARCHAR(45) NULL"),
    ("ip_forwarded", "VARCHAR(45) NULL"),
    ("ua", "VARCHAR(120) NULL"),
    ("request_id", "VARCHAR(36) NULL"),
    ("suppressed", "INT NOT NULL DEFAULT 0"),
    ("last_occurred_at", "DATETIME NULL"),
    ("identity", "VARCHAR(8) NULL"),
    ("wp_user_id", "INT NULL"),
)


def _ensure_account_indexes(conn) -> None:
    """wp_user_id 索引（三方言）；用 sqlite_master / information_schema 做幂等守卫。

    列不存在就跳过（老库可能还没跑 ops 前置脚本），不在这里偷偷补列。
    auth_events 的索引由 ops 前置脚本做：MySQL 分支只检测缺索引并告警。
    """
    dialect = conn.dialect.name
    if dialect == "sqlite":
        tables = {
            str(r[0])
            for r in conn.execute(
                text("SELECT name FROM sqlite_master WHERE type='table'")
            ).fetchall()
        }
        # 按 (表名, 索引名) 判重：同名索引可能建在别的表上，只比名字会误判「已存在」
        have = {
            (str(r[0]), str(r[1]))
            for r in conn.execute(
                text("SELECT tbl_name, name FROM sqlite_master WHERE type='index'")
            ).fetchall()
        }
        for table, index_name, column in _ACCOUNT_INDEXES:
            if table not in tables or (table, index_name) in have:
                continue
            cols = {
                str(r[1])
                for r in conn.execute(text("PRAGMA table_info(%s)" % table)).fetchall()
            }
            if column not in cols:
                continue
            conn.execute(text("CREATE INDEX %s ON %s (%s)" % (index_name, table, column)))
    elif dialect.startswith(("mysql", "mariadb")):
        for table, index_name, column in _ACCOUNT_INDEXES:
            if not conn.execute(
                text(
                    "SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() "
                    "AND TABLE_NAME = :t AND COLUMN_NAME = :c LIMIT 1"
                ),
                {"t": table, "c": column},
            ).first():
                continue
            if conn.execute(
                text(
                    "SELECT 1 FROM information_schema.STATISTICS WHERE TABLE_SCHEMA = DATABASE() "
                    "AND TABLE_NAME = :t AND INDEX_NAME = :i LIMIT 1"
                ),
                {"t": table, "i": index_name},
            ).first():
                continue
            if table in _LARGE_INDEX_TABLES:
                log.warning(
                    "%s 缺少索引 %s：启动期不建（统一走 ops 前置脚本），"
                    "请由 ops 执行 auth-server/scripts/ops/add_account_columns.sql",
                    table,
                    index_name,
                )
                continue
            conn.execute(text("CREATE INDEX %s ON %s (%s)" % (index_name, table, column)))
    elif dialect.startswith("postgres"):
        for table, index_name, column in _ACCOUNT_INDEXES:
            if not conn.execute(
                text(
                    "SELECT 1 FROM information_schema.columns "
                    "WHERE table_schema = current_schema() "
                    "AND table_name = :t AND column_name = :c LIMIT 1"
                ),
                {"t": table, "c": column},
            ).first():
                continue
            conn.execute(
                text("CREATE INDEX IF NOT EXISTS %s ON %s (%s)" % (index_name, table, column))
            )


def ensure_schema() -> None:
    """已有库补列（create_all 不会 ALTER）。"""
    with engine.begin() as conn:
        dialect = engine.dialect.name
        if dialect == "sqlite":
            game_cols = {r[1] for r in conn.execute(text("PRAGMA table_info(games)")).fetchall()}
            if "menu_template" not in game_cols:
                conn.execute(text("ALTER TABLE games ADD COLUMN menu_template VARCHAR(64)"))
            if "card_auth_enabled" not in game_cols:
                conn.execute(
                    text("ALTER TABLE games ADD COLUMN card_auth_enabled BOOLEAN DEFAULT 1")
                )
            # 2026-12-01：权威登录模式三态（off/card/account）。
            # 刻意**不带默认值**加列：带 DEFAULT 会把存量行直接填成 'off'，
            # 文末「按 card_auth_enabled 回填」就永远不命中（老库会把需卡游戏降级成免卡）。
            if "auth_mode" not in game_cols:
                conn.execute(text("ALTER TABLE games ADD COLUMN auth_mode VARCHAR(8)"))
            if "download_url" not in game_cols:
                conn.execute(
                    text("ALTER TABLE games ADD COLUMN download_url VARCHAR(512)")
                )
            if "updated_at" not in game_cols:
                conn.execute(
                    text("ALTER TABLE games ADD COLUMN updated_at TIMESTAMP")
                )
            card_cols = {
                r[1] for r in conn.execute(text("PRAGMA table_info(card_keys)")).fetchall()
            }
            if "legacy_device_ids" not in card_cols:
                conn.execute(text("ALTER TABLE card_keys ADD COLUMN legacy_device_ids TEXT"))
            if "max_devices" not in card_cols:
                conn.execute(
                    text("ALTER TABLE card_keys ADD COLUMN max_devices INTEGER DEFAULT 1")
                )
            ann_cols = {
                r[1] for r in conn.execute(text("PRAGMA table_info(announcements)")).fetchall()
            }
            if "visibility" not in ann_cols:
                conn.execute(
                    text(
                        "ALTER TABLE announcements ADD COLUMN visibility VARCHAR(16) DEFAULT 'always'"
                    )
                )
            if "start_at" not in ann_cols:
                conn.execute(text("ALTER TABLE announcements ADD COLUMN start_at TIMESTAMP"))
            if "end_at" not in ann_cols:
                conn.execute(text("ALTER TABLE announcements ADD COLUMN end_at TIMESTAMP"))
            if "action_url" not in ann_cols:
                conn.execute(text("ALTER TABLE announcements ADD COLUMN action_url VARCHAR(512)"))
            if "action_label" not in ann_cols:
                conn.execute(text("ALTER TABLE announcements ADD COLUMN action_label VARCHAR(64)"))
            if "popup_mode" not in ann_cols:
                conn.execute(
                    text(
                        "ALTER TABLE announcements ADD COLUMN popup_mode VARCHAR(16) "
                        "DEFAULT 'every_open'"
                    )
                )
            # 2026-11-23 公告卡三按钮（关闭程序 / 跳转 / 关闭进游戏）
            if "exit_enabled" not in ann_cols:
                conn.execute(
                    text(
                        "ALTER TABLE announcements ADD COLUMN exit_enabled "
                        "BOOLEAN DEFAULT 0"
                    )
                )
            if "exit_label" not in ann_cols:
                conn.execute(
                    text("ALTER TABLE announcements ADD COLUMN exit_label VARCHAR(32)")
                )
            if "close_label" not in ann_cols:
                conn.execute(
                    text("ALTER TABLE announcements ADD COLUMN close_label VARCHAR(32)")
                )
            toast_cols = {
                r[1] for r in conn.execute(text("PRAGMA table_info(toast_messages)")).fetchall()
            }
            if "sort_order" not in toast_cols:
                conn.execute(
                    text("ALTER TABLE toast_messages ADD COLUMN sort_order INTEGER DEFAULT 0")
                )
            # 2026-12-01 社区账号会话：会话表新增 wp_user_id / wp_username
            st_cols = {
                r[1] for r in conn.execute(text("PRAGMA table_info(session_tokens)")).fetchall()
            }
            if "wp_user_id" not in st_cols:
                conn.execute(text("ALTER TABLE session_tokens ADD COLUMN wp_user_id INTEGER"))
            if "wp_username" not in st_cols:
                conn.execute(text("ALTER TABLE session_tokens ADD COLUMN wp_username VARCHAR(64)"))
            # card_id 放开非空（账号会话没有卡密）：SQLite 改不了列约束，走标准表重建。
            # 只在「确实还是 NOT NULL 且无外键引用」时执行；新库由 create_all 直接建成可空。
            _sqlite_relax_session_card_id(conn)
        elif dialect.startswith("mysql") or dialect.startswith("mariadb"):
            # MySQL 5.7 不支持 ADD COLUMN IF NOT EXISTS，只能先查 information_schema 再决定。
            # 新表（game_channels / update_requests）由上面的 create_all 自动建立，这里只补老表新增列。
            # 2026-11-22：「请求更新」用的游戏级开关
            game_cols = {
                r[0]
                for r in conn.execute(
                    text(
                        "SELECT COLUMN_NAME FROM information_schema.COLUMNS "
                        "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'games'"
                    )
                ).fetchall()
            }
            if "request_updates_enabled" not in game_cols:
                conn.execute(
                    text(
                        "ALTER TABLE games ADD COLUMN request_updates_enabled "
                        "TINYINT(1) NOT NULL DEFAULT 1"
                    )
                )
            # 2026-12-01：权威登录模式三态。先加**可空无默认值**列，让存量行为 NULL，
            # 由文末按 card_auth_enabled 回填后再收紧为 NOT NULL DEFAULT 'off'。
            if "auth_mode" not in game_cols:
                conn.execute(text("ALTER TABLE games ADD COLUMN auth_mode VARCHAR(8) NULL"))
            # 2026-11-23 公告卡三按钮：MySQL 5.7 无 IF NOT EXISTS，先查 information_schema
            ann_cols = {
                r[0]
                for r in conn.execute(
                    text(
                        "SELECT COLUMN_NAME FROM information_schema.COLUMNS "
                        "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'announcements'"
                    )
                ).fetchall()
            }
            if "exit_enabled" not in ann_cols:
                conn.execute(
                    text(
                        "ALTER TABLE announcements ADD COLUMN exit_enabled "
                        "TINYINT(1) NOT NULL DEFAULT 0"
                    )
                )
            if "exit_label" not in ann_cols:
                conn.execute(
                    text("ALTER TABLE announcements ADD COLUMN exit_label VARCHAR(32) NULL")
                )
            if "close_label" not in ann_cols:
                conn.execute(
                    text("ALTER TABLE announcements ADD COLUMN close_label VARCHAR(32) NULL")
                )
        elif dialect.startswith("postgres"):
            # 注意：以下均为 PostgreSQL 专有语法（ADD COLUMN IF NOT EXISTS /
            # ALTER COLUMN ... TYPE）。MySQL 不支持，会在启动时抛错。
            # 全新 MySQL 库的表结构完全由 create_all 建立，无需补列，故仅限 PG。
            conn.execute(
                text("ALTER TABLE games ADD COLUMN IF NOT EXISTS menu_template VARCHAR(64)")
            )
            conn.execute(
                text(
                    "ALTER TABLE games ADD COLUMN IF NOT EXISTS "
                    "card_auth_enabled BOOLEAN DEFAULT TRUE"
                )
            )
            conn.execute(
                text("ALTER TABLE games ADD COLUMN IF NOT EXISTS download_url VARCHAR(2048)")
            )
            conn.execute(
                text("ALTER TABLE games ALTER COLUMN download_url TYPE VARCHAR(2048)")
            )
            conn.execute(
                text("ALTER TABLE games ADD COLUMN IF NOT EXISTS updated_at TIMESTAMPTZ")
            )
            # 2026-12-01：权威登录模式三态。加可空列 → 文末按 card_auth_enabled 回填 →
            # 再收紧 NOT NULL DEFAULT 'off'（见文末「回填后收紧列约束」）。
            conn.execute(
                text("ALTER TABLE games ADD COLUMN IF NOT EXISTS auth_mode VARCHAR(8)")
            )
            # 账号会话没有卡密：card_id 放开非空 + 补 wp_* 列
            conn.execute(
                text("ALTER TABLE session_tokens ADD COLUMN IF NOT EXISTS wp_user_id INTEGER")
            )
            conn.execute(
                text("ALTER TABLE session_tokens ADD COLUMN IF NOT EXISTS wp_username VARCHAR(64)")
            )
            conn.execute(
                text("ALTER TABLE session_tokens ALTER COLUMN card_id DROP NOT NULL")
            )
            conn.execute(
                text("ALTER TABLE card_keys ADD COLUMN IF NOT EXISTS legacy_device_ids TEXT")
            )
            conn.execute(
                text("ALTER TABLE card_keys ADD COLUMN IF NOT EXISTS max_devices INTEGER DEFAULT 1")
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS "
                    "visibility VARCHAR(16) DEFAULT 'always'"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS start_at TIMESTAMPTZ"
                )
            )
            conn.execute(
                text("ALTER TABLE announcements ADD COLUMN IF NOT EXISTS end_at TIMESTAMPTZ")
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS action_url VARCHAR(512)"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS action_label VARCHAR(64)"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS "
                    "popup_mode VARCHAR(16) DEFAULT 'every_open'"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS "
                    "exit_enabled BOOLEAN DEFAULT FALSE"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS "
                    "exit_label VARCHAR(32)"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE announcements ADD COLUMN IF NOT EXISTS "
                    "close_label VARCHAR(32)"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE toast_messages ADD COLUMN IF NOT EXISTS "
                    "sort_order INTEGER DEFAULT 0"
                )
            )

        # 2026-11-15 遥测可信化：只做 additive 可空列（历史行保持 NULL = unknown，
        # 不把「加列时刻」伪装成首次观察时间）。索引不在这里建：auth_events 的索引统一
        # 由 ops 前置脚本 add_account_columns.sql 执行，启动期只检测并告警。
        if dialect == "sqlite":
            pcols = {
                r[1]
                for r in conn.execute(text("PRAGMA table_info(online_presence)")).fetchall()
            }
            if "created_at" not in pcols:
                conn.execute(text("ALTER TABLE online_presence ADD COLUMN created_at TIMESTAMP"))
            if "card_verified_at" not in pcols:
                conn.execute(
                    text("ALTER TABLE online_presence ADD COLUMN card_verified_at TIMESTAMP")
                )
            if "last_authenticated_at" not in pcols:
                conn.execute(
                    text(
                        "ALTER TABLE online_presence ADD COLUMN "
                        "last_authenticated_at TIMESTAMP"
                    )
                )
            # 2026-11-23 游客统计：identity + guest_seen_at
            if "guest_seen_at" not in pcols:
                conn.execute(
                    text("ALTER TABLE online_presence ADD COLUMN guest_seen_at TIMESTAMP")
                )
            if "identity" not in pcols:
                conn.execute(
                    text("ALTER TABLE online_presence ADD COLUMN identity VARCHAR(8)")
                )
            # 2026-12-01：账号在线归属（卡密行为 NULL）
            if "wp_user_id" not in pcols:
                conn.execute(
                    text("ALTER TABLE online_presence ADD COLUMN wp_user_id INTEGER")
                )
            ecols = {
                r[1] for r in conn.execute(text("PRAGMA table_info(auth_events)")).fetchall()
            }
            for col, ddl in (
                ("result", "VARCHAR(8)"),
                ("reason", "VARCHAR(32)"),
                ("ip", "VARCHAR(45)"),
                ("ip_forwarded", "VARCHAR(45)"),
                ("ua", "VARCHAR(120)"),
                ("request_id", "VARCHAR(36)"),
                ("suppressed", "INTEGER DEFAULT 0"),
                ("last_occurred_at", "TIMESTAMP"),
                ("identity", "VARCHAR(8)"),
                ("wp_user_id", "INTEGER"),
            ):
                if col not in ecols:
                    conn.execute(text(f"ALTER TABLE auth_events ADD COLUMN {col} {ddl}"))
        elif dialect == "postgresql":
            conn.execute(
                text("ALTER TABLE online_presence ADD COLUMN IF NOT EXISTS created_at TIMESTAMPTZ")
            )
            conn.execute(
                text(
                    "ALTER TABLE online_presence ADD COLUMN IF NOT EXISTS "
                    "card_verified_at TIMESTAMPTZ"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE online_presence ADD COLUMN IF NOT EXISTS "
                    "last_authenticated_at TIMESTAMPTZ"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE online_presence ADD COLUMN IF NOT EXISTS "
                    "guest_seen_at TIMESTAMPTZ"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE online_presence ADD COLUMN IF NOT EXISTS identity VARCHAR(8)"
                )
            )
            conn.execute(
                text(
                    "ALTER TABLE online_presence ADD COLUMN IF NOT EXISTS wp_user_id INTEGER"
                )
            )
            for col, ddl in (
                ("result", "VARCHAR(8)"),
                ("reason", "VARCHAR(32)"),
                ("ip", "VARCHAR(45)"),
                ("ip_forwarded", "VARCHAR(45)"),
                ("ua", "VARCHAR(120)"),
                ("request_id", "VARCHAR(36)"),
                ("suppressed", "INTEGER DEFAULT 0"),
                ("last_occurred_at", "TIMESTAMPTZ"),
                ("identity", "VARCHAR(8)"),
                ("wp_user_id", "INTEGER"),
            ):
                conn.execute(
                    text(f"ALTER TABLE auth_events ADD COLUMN IF NOT EXISTS {col} {ddl}")
                )

        elif dialect in ("mysql", "mariadb"):
            # MySQL 5.7 不支持 ADD COLUMN IF NOT EXISTS：查 information_schema 再补。
            # 生产库历史上靠手工 ALTER，这里补齐后新环境可自动就位（幂等）。
            def _cols(table: str) -> set[str]:
                rows = conn.execute(
                    text(
                        "SELECT COLUMN_NAME FROM information_schema.COLUMNS "
                        "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = :t"
                    ),
                    {"t": table},
                ).fetchall()
                return {(r[0] or "").lower() for r in rows}

            pcols = _cols("online_presence")
            for col, ddl in (
                ("created_at", "DATETIME NULL"),
                ("card_verified_at", "DATETIME NULL"),
                ("last_authenticated_at", "DATETIME NULL"),
                ("identity", "VARCHAR(8) NULL"),
                ("guest_seen_at", "DATETIME NULL"),
                ("wp_user_id", "INT NULL"),
            ):
                if col not in pcols:
                    conn.execute(text(f"ALTER TABLE online_presence ADD COLUMN {col} {ddl}"))
            # 2026-12-01（账号上线）：auth_events 的加列与索引一律走部署前置步骤
            # add_account_columns.sql（统一、可重复、不拿元数据锁），
            # 启动期只检测缺列并告警，**不在这里做 DDL**。
            ecols = _cols("auth_events")
            missing = [col for col, _ddl in _AUTH_EVENT_COLS_MYSQL if col not in ecols]
            if missing:
                log.warning(
                    "auth_events 缺少列 %s：启动期跳过 DDL（统一走 ops 前置脚本），"
                    "请由 ops 执行 auth-server/scripts/ops/add_account_columns.sql",
                    ", ".join(missing),
                )

            # 2026-12-01 社区账号会话：session_tokens 补 wp_* 列，card_id 放开非空
            scols = _cols("session_tokens")
            for col, ddl in (
                ("wp_user_id", "INT NULL"),
                ("wp_username", "VARCHAR(64) NULL"),
            ):
                if col not in scols:
                    conn.execute(text(f"ALTER TABLE session_tokens ADD COLUMN {col} {ddl}"))
            if scols:
                nullable = conn.execute(
                    text(
                        "SELECT IS_NULLABLE FROM information_schema.COLUMNS "
                        "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'session_tokens' "
                        "AND COLUMN_NAME = 'card_id'"
                    )
                ).fetchone()
                # 只在确实还是 NOT NULL 时才 MODIFY（避免每次启动都拿元数据锁）
                if nullable and str(nullable[0]).upper() == "NO":
                    conn.execute(
                        text("ALTER TABLE session_tokens MODIFY COLUMN card_id INT NULL")
                    )

        # 2026-12-01 老数据幂等回填：auth_mode 为空时按旧的布尔字段补值（只补空值）。
        # 口径：card_auth_enabled=1 → 'card'，=0 → 'off'；该列本身为 NULL 的行保守按 'card'，
        # 只有完全无依据的残行才落 'off'。
        _true_lit = "TRUE" if dialect.startswith("postgres") else "1"
        _false_lit = "FALSE" if dialect.startswith("postgres") else "0"
        for _mode, _lit in (("card", _true_lit), ("off", _false_lit)):
            conn.execute(
                text(
                    "UPDATE games SET auth_mode = :mode "
                    "WHERE (auth_mode IS NULL OR auth_mode = '') "
                    f"AND card_auth_enabled = {_lit}"
                ),
                {"mode": _mode},
            )
        # 走到这里仍是空值的行 = card_auth_enabled 本身为 NULL（历史脏数据）。
        # 保守口径：NULL 按「需卡密」处理（'card'），与后台 _game_dict 的老兜底一致，
        # 避免把真正的需卡游戏降级成免登录。
        conn.execute(
            text(
                "UPDATE games SET auth_mode = 'card' "
                "WHERE (auth_mode IS NULL OR auth_mode = '') "
                "AND card_auth_enabled IS NULL"
            )
        )
        conn.execute(
            text(
                "UPDATE games SET auth_mode = 'off' "
                "WHERE auth_mode IS NULL OR auth_mode = ''"
            )
        )
        # 回填后收紧列约束（只在确实需要时执行，避免每次启动拿元数据锁）。
        # SQLite 无法改列约束：可空列在这里够用，新库由 create_all 直接建成
        # NOT NULL DEFAULT 'off'，ORM 写入永远带值。
        if dialect in ("mysql", "mariadb"):
            info = conn.execute(
                text(
                    "SELECT IS_NULLABLE, COLUMN_DEFAULT FROM information_schema.COLUMNS "
                    "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'games' "
                    "AND COLUMN_NAME = 'auth_mode'"
                )
            ).fetchone()
            if info is not None and (
                str(info[0]).upper() == "YES" or info[1] is None
            ):
                conn.execute(
                    text(
                        "ALTER TABLE games MODIFY COLUMN auth_mode "
                        "VARCHAR(8) NOT NULL DEFAULT 'off'"
                    )
                )
            # 2026-12-01：games.card_auth_enabled 自本日起只是「遗留列」——权威语义在 auth_mode，
            # ORM 已把它映射成可空（models.Game._card_auth_enabled_legacy, nullable=True）。
            # 但老库那一列还是 NOT NULL 且无 DEFAULT，建游戏时 SQLAlchemy 仍会把它带进 INSERT
            # 并写 NULL ⇒ MySQL 直接 1048 IntegrityError（大话蜀山 dhss 新建游戏三连败实证）。
            # 只在确实 NOT NULL 时 MODIFY：幂等，且不每次启动都拿元数据锁。
            ca_null = conn.execute(
                text(
                    "SELECT IS_NULLABLE FROM information_schema.COLUMNS "
                    "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'games' "
                    "AND COLUMN_NAME = 'card_auth_enabled'"
                )
            ).fetchone()
            if ca_null is not None and str(ca_null[0]).upper() == "NO":
                conn.execute(
                    text(
                        "ALTER TABLE games MODIFY COLUMN card_auth_enabled "
                        "TINYINT(1) NULL DEFAULT NULL"
                    )
                )
                log.info(
                    "games.card_auth_enabled 已放开为可空"
                    "（遗留列，登录模式以 auth_mode 为准）"
                )
        elif dialect.startswith("postgres"):
            conn.execute(
                text("ALTER TABLE games ALTER COLUMN auth_mode SET DEFAULT 'off'")
            )
            conn.execute(text("ALTER TABLE games ALTER COLUMN auth_mode SET NOT NULL"))

        # 一码多设备（2026-10-31）：新表由 create_all 建好；这里兜底建一次并回填老数据
        CardDevice.__table__.create(bind=conn, checkfirst=True)
        conn.execute(
            text(
                "INSERT INTO card_devices (card_id, device_id, bound_at, last_seen_at) "
                "SELECT c.id, c.device_id, "
                "COALESCE(c.activated_at, c.created_at), "
                "COALESCE(c.updated_at, c.activated_at, c.created_at) "
                "FROM card_keys c WHERE c.device_id IS NOT NULL AND c.device_id <> '' "
                "AND NOT EXISTS (SELECT 1 FROM card_devices d WHERE d.card_id = c.id)"
            )
        )

        # 2026-12-01 社区账号：三张表按 wp_user_id 查询（会话/在线/事件），必须建索引。
        # 幂等：sqlite_master / information_schema 先查后建；列不存在则跳过。
        _ensure_account_indexes(conn)

        # 2026-12-18 原生菜单「游戏状态」总开关：旧库给 native_menu_games 补 enabled 列。
        nm_game_cols = {c["name"] for c in sa_inspect(conn).get_columns("native_menu_games")}
        if "enabled" not in nm_game_cols:
            default_sql = "TRUE" if dialect.startswith("postgres") else "1"
            conn.execute(text(
                "ALTER TABLE native_menu_games ADD COLUMN enabled BOOLEAN NOT NULL DEFAULT " + default_sql
            ))
        # 2026-12-18 原生菜单「登录模式」：旧库补 auth_mode 列（off=免登录 / account=账号登录）。
        if "auth_mode" not in nm_game_cols:
            conn.execute(text(
                "ALTER TABLE native_menu_games ADD COLUMN auth_mode VARCHAR(16) NOT NULL DEFAULT 'off'"
            ))
        # 2026-12-18 原生菜单游戏详情：下载渠道 / 游戏渠道 / 请求更新开关（旧库补列）。
        if "download_url" not in nm_game_cols:
            conn.execute(text("ALTER TABLE native_menu_games ADD COLUMN download_url VARCHAR(2048)"))
        if "channels_json" not in nm_game_cols:
            conn.execute(text("ALTER TABLE native_menu_games ADD COLUMN channels_json TEXT"))
        if "request_updates_enabled" not in nm_game_cols:
            true_default = "TRUE" if dialect.startswith("postgres") else "1"
            conn.execute(text(
                "ALTER TABLE native_menu_games ADD COLUMN request_updates_enabled "
                "BOOLEAN NOT NULL DEFAULT " + true_default
            ))
        # 2026-12-18 原生菜单「解锁方式」：旧库给 native_menu_feature_policies 补列。
        nm_policy_cols = {c["name"] for c in sa_inspect(conn).get_columns("native_menu_feature_policies")}
        for col, ddl in (
            ("unlock_type", "VARCHAR(16) NOT NULL DEFAULT 'free'"),
            ("vip_level", "INT NOT NULL DEFAULT 0"),
            ("points_cost", "INT NOT NULL DEFAULT 0"),
            ("points_mode", "VARCHAR(16) NOT NULL DEFAULT ''"),
        ):
            if col not in nm_policy_cols:
                conn.execute(text(
                    f"ALTER TABLE native_menu_feature_policies ADD COLUMN {col} {ddl}"
                ))


def seed_db() -> None:
    db = SessionLocal()
    try:
        # 先种模板（仅补缺失，不覆盖后台已改内容）
        seed_builtin_templates(db)

        if not db.query(AdminUser).filter(AdminUser.username == settings.admin_username).first():
            db.add(
                AdminUser(
                    username=settings.admin_username,
                    password_hash=hash_password(settings.admin_password),
                )
            )

        default_gid = settings.default_game_id
        g = db.query(Game).filter(Game.game_id == default_gid).first()
        if not g:
            tid = resolve_template_id(db, default_gid, None)
            g = Game(
                game_id=default_gid,
                name=settings.default_game_name,
                enabled=True,
                menu_template=tid,
            )
            db.add(g)
            db.flush()
            if tid:
                sync_game_features(db, g, template_id=tid, mode="fill")
        elif db.query(FeatureFlag).filter(FeatureFlag.game_id == default_gid).count() == 0:
            tid = resolve_template_id(db, default_gid, g.menu_template)
            if tid:
                sync_game_features(db, g, template_id=tid, mode="fill")

        # 公告 / 开屏 Toast 均不预置：由后台自行发布；避免每次重启在空表时又插一条欢迎公告
        db.commit()
    finally:
        db.close()


@app.on_event("startup")
def on_startup():
    Base.metadata.create_all(bind=engine)
    ensure_schema()
    seed_db()


app.include_router(client.router)
app.include_router(admin.router)
# 前台「请求更新」公开接口（2026-11-22）
app.include_router(public.router)
# 原生菜单上报/审核（独立于旧菜单模板与游戏列表）
app.include_router(native_menu.router)
app.include_router(native_menu.admin_router)
app.include_router(guard.router)
app.include_router(guard.admin_router)


@app.middleware("http")
async def guard_response_middleware(request: Request, call_next):
    """有效 Guard 会话的 /v1/native-menu/* 响应做加密封装（客户端 native 解密后解析）。"""
    response = await call_next(request)
    session_key = getattr(request.state, "guard_session_key", None)
    if not session_key:
        return response
    path = request.url.path
    if path.startswith("/v1/guard/") or path.startswith("/v1/admin/") or path.startswith("/admin"):
        return response
    if response.status_code != 200:
        return response
    content_type = ""
    try:
        content_type = (response.headers.get("content-type") or "").lower()
    except Exception:
        pass
    if "application/json" not in content_type:
        return response
    try:
        if hasattr(response, "body_iterator"):
            chunks = []
            async for chunk in response.body_iterator:
                chunks.append(chunk)
            body = b"".join(chunks)
        else:
            body = getattr(response, "body", b"") or b""
        envelope = guard_service.encrypt_payload("resp", session_key, body)
        content = json.dumps(envelope, separators=(",", ":")).encode("utf-8")
        headers = dict(response.headers)
        headers.pop("content-length", None)
        headers["content-length"] = str(len(content))
        return Response(content=content, status_code=response.status_code, headers=headers, media_type="application/json")
    except Exception:
        log.exception("guard response encrypt failed")
        return response

static_dir = Path(__file__).resolve().parent.parent / "static" / "admin"
if static_dir.exists():
    app.mount("/admin", StaticFiles(directory=str(static_dir), html=True), name="admin")


@app.get("/health")
def health():
    return {"ok": True, "app": settings.app_name}


@app.get("/")
def root():
    # 故意不跳转后台：根路径一律 404，避免直接暴露管理入口
    raise HTTPException(status_code=404, detail="Not Found")
