"""社区账号（WordPress）只读校验 —— 2026-12-01。

服务端直连社区库（MySQL，库名 wp_59226015，与星光库同实例）只做 SELECT：
wp_users 查人 + 校验密码、wp_usermeta 查 VIP、wp_options 取 Zibll 主题的 VIP 等级名。

三条纪律：
1. 只读：连接串由 settings.database_url 派生（同主机同账号，只换库名），口令不落代码；
   .env 可用 WP_DB_URL 显式覆盖。任何写操作都不允许出现在本模块。
2. 不落凭证：密码只在内存里参与 HMAC/bcrypt 校验，不写日志、不进 auth_events。
3. 不重复反序列化：wp_options 的 zibll_options 有 175KB，解析结果按 TTL 缓存；
   单个用户的 VIP 结论同样缓存，登录/心跳不反复解析。

密码格式（WP 6.8+ wp_hash_password）：
    base64( hash_hmac('sha384', password, 'wp-sha384', raw) ) -> bcrypt($2y$)
存储值形如 "$wp$2y$10$..."：去掉前 3 个字符 "$wp" 后就是标准 bcrypt 串。
现网 59/59 个账号都是这个格式，旧的 "$P$"（phpass）不再支持。
"""

from __future__ import annotations

import base64
import hashlib
import hmac
import json
import logging
import os
import re
import subprocess
import threading
import time
import urllib.parse
from datetime import datetime, timedelta, timezone
from typing import Any, Iterable, Optional

import bcrypt
from sqlalchemy import bindparam, create_engine, text
from sqlalchemy.engine import Engine, make_url

from ..config import get_settings

# 社区库固定库名（与星光库同实例、同账号，只是 database 段不同）
WP_DATABASE = "wp_59226015"
# WordPress 默认表前缀；本库就是默认前缀
WP_PREFIX = "wp_"
# WP 预哈希的自定义 pepper：WP 6.8+ 写死 'wp-sha384'
WP_PREHASH_KEY = b"wp-sha384"
# 北京时间（无夏令时，用固定偏移，避免 Windows 缺 tzdata 时 ZoneInfo 报错）
CST = timezone(timedelta(hours=8))

VIP_CACHE_TTL = 300.0
OPTIONS_CACHE_TTL = 300.0

log = logging.getLogger(__name__)

_engine: Optional[Engine] = None
_engine_lock = threading.Lock()
_cache_lock = threading.Lock()
_vip_cache: dict[int, tuple[float, dict[str, Any]]] = {}
_options_cache: dict[str, tuple[float, dict[Any, Any]]] = {}


class WpLookupError(RuntimeError):
    """社区库不可用 / 查询失败 —— 调用方按 fail closed 处理（503），不放行也不误判凭证错。"""


def derive_wp_db_url(database_url: str) -> str:
    """从星光库连接串派生社区库连接串：同主机/账号/驱动，只替换 database 段。"""
    url = make_url(database_url)
    # 必须用 render_as_string(hide_password=False)：str(URL) 默认把口令渲染成 "***"，
    # 派生出来的连接串会直接 1045（2026-12-01 生产实测）。口令只存在于内存中的连接串，
    # 本函数不打印、不落日志、不落盘。
    return url.set(database=WP_DATABASE).render_as_string(hide_password=False)


def wp_db_url() -> str:
    """社区库连接串：WP_DB_URL 优先，否则由 database_url 派生。"""
    raw = (getattr(get_settings(), "wp_db_url", "") or "").strip()
    if raw:
        return raw
    return derive_wp_db_url(get_settings().database_url)


def get_wp_engine() -> Engine:
    """社区库只读 engine（进程内单例，懒建；测试可整函数替换）。"""
    global _engine
    if _engine is None:
        with _engine_lock:
            if _engine is None:
                _engine = create_engine(
                    wp_db_url(),
                    pool_pre_ping=True,
                    pool_recycle=1800,
                    pool_size=2,
                    max_overflow=2,
                    future=True,
                )
    return _engine


def reset_engine() -> None:
    """丢弃已建连接（改配置/测试切换库时用，不对外暴露）。"""
    global _engine
    with _engine_lock:
        if _engine is not None:
            try:
                _engine.dispose()
            except Exception:  # noqa: BLE001 - 释放失败不影响后续重建
                pass
        _engine = None


def clear_caches() -> None:
    with _cache_lock:
        _vip_cache.clear()
        _options_cache.clear()


# ---------------------------------------------------------------- 密码


def _prehash(password: str) -> bytes:
    """WP 预哈希：base64(hmac_sha384(password, 'wp-sha384', raw))。"""
    digest = hmac.new(
        WP_PREHASH_KEY, password.encode("utf-8"), hashlib.sha384
    ).digest()
    return base64.b64encode(digest)


def wp_check_password(password: str, hashed: str) -> bool:
    """校验 WP 7.x 密码（"$wp$2y$..."）。格式不认识一律 False，不抛异常。"""
    if not password or not hashed:
        return False
    raw = hashed.strip()
    if not raw.startswith("$wp$"):
        return False
    bcrypt_part = raw[3:]
    try:
        return bool(bcrypt.checkpw(_prehash(password), bcrypt_part.encode("utf-8")))
    except (ValueError, TypeError):
        return False


def wp_hash_password(password: str, rounds: int = 10) -> str:
    """生成 WP 7.x 格式密码串（自测/工具用；生产改密码仍走 WordPress）。

    bcrypt 4.0.1 只肯产出 "$2b$"，而 WP 落盘是 "$2y$"；两者算法一致，
    这里按 WP 口径写成 "$2y$"（校验端同样接受）。
    """
    hashed = bcrypt.hashpw(_prehash(password), bcrypt.gensalt(rounds=rounds))
    if hashed.startswith(b"$2b$"):
        hashed = b"$2y$" + hashed[4:]
    return "$wp" + hashed.decode("utf-8")


# ---------------------------------------------------------------- 极简 PHP unserialize


class _Unserializer:
    """覆盖 a:/s:/i:/b:/d:/N; 与嵌套，外加 O:（按属性个数解析）与 C:（按字节长度跳过）。

    - O:<类名长度>:"<类名>":<属性个数>:{<键><值>×个数}：第三个数字是**属性个数**，
      属性键值要按 unserialize 语法逐个解析（可再嵌套 a:/O:/C:），解析完丢弃、只返回 None。
      按「字节长度」跳会直接错位（旧实现的 bug：对象之后的键全报废）。
    - C:<类名长度>:"<类名>":<序列化体长度>:{...}：第三个数才是字节长度，按长度跳。

    按字节解析：s:LEN:"..." 的 LEN 是字节数，中文名按字符算会错位。
    """

    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0

    def _peek(self) -> int:
        if self.pos >= len(self.data):
            raise ValueError("unserialize: unexpected end")
        return self.data[self.pos]

    def _expect(self, ch: bytes) -> None:
        if self.data[self.pos : self.pos + len(ch)] != ch:
            raise ValueError("unserialize: expect %r at %d" % (ch, self.pos))
        self.pos += len(ch)

    def _read_until(self, ch: bytes) -> bytes:
        idx = self.data.find(ch, self.pos)
        if idx < 0:
            raise ValueError("unserialize: missing %r" % ch)
        out = self.data[self.pos : idx]
        self.pos = idx + len(ch)
        return out

    def parse(self) -> Any:
        kind = self._peek()
        if kind == ord("N"):
            self.pos += 1
            self._expect(b";")
            return None
        if kind == ord("b"):
            self.pos += 1
            self._expect(b":")
            val = self._read_until(b";")
            return val.strip() == b"1"
        if kind == ord("i"):
            self.pos += 1
            self._expect(b":")
            return int(self._read_until(b";"))
        if kind == ord("d"):
            self.pos += 1
            self._expect(b":")
            return float(self._read_until(b";"))
        if kind == ord("s"):
            self.pos += 1
            self._expect(b":")
            length = int(self._read_until(b":"))
            self._expect(b'"')
            raw = self.data[self.pos : self.pos + length]
            if len(raw) != length:
                raise ValueError("unserialize: short string")
            self.pos += length
            self._expect(b'";')
            return raw.decode("utf-8", "replace")
        if kind == ord("a"):
            self.pos += 1
            self._expect(b":")
            # PHP 数组格式是 a:<元素个数>:{...}：个数后面是 ":"，之后才是 "{"。
            count = int(self._read_until(b":"))
            self._expect(b"{")
            out: dict[Any, Any] = {}
            for _ in range(max(count, 0)):
                key = self.parse()
                out[key] = self.parse()
            self._expect(b"}")
            return out
        if kind == ord("O"):
            # PHP 对象：O:<类名长度>:"<类名>":<属性个数>:{<键><值> × 属性个数}
            # 第三个数字是**属性个数**（不是字节长度）：必须按 unserialize 语法逐个解析
            # 属性键值（值里可再嵌套 a:/s:/O:/C:），解析结果丢弃、只返回 None 占位。
            # 旧实现按「字节长度」跳过，一个带属性的对象就会让后面的所有键错位报废。
            self.pos += 1
            self._expect(b":")
            name_len = int(self._read_until(b":"))
            self._expect(b'"')
            if self.pos + name_len > len(self.data):
                raise ValueError("unserialize: short object class name")
            self.pos += name_len
            self._expect(b'":')
            count = int(self._read_until(b":"))
            self._expect(b"{")
            for _ in range(max(count, 0)):
                self.parse()  # 属性名
                self.parse()  # 属性值（递归，可能是数组/嵌套对象）
            self._expect(b"}")
            return None
        if kind == ord("C"):
            # 自定义对象（C:，如 ArrayObject/闭包包装）：第三个数才是**序列化体字节长度**。
            # 内部是 PHP 自己的私有协议，不解析，按长度精确跳过即可（这里的长度是真的字节数）。
            self.pos += 1
            self._expect(b":")
            name_len = int(self._read_until(b":"))
            self._expect(b'"')
            if self.pos + name_len > len(self.data):
                raise ValueError("unserialize: short object class name")
            self.pos += name_len
            self._expect(b'":')
            body_len = int(self._read_until(b":"))
            self._expect(b"{")
            if self.pos + body_len > len(self.data):
                raise ValueError("unserialize: short object body")
            self.pos += body_len
            self._expect(b"}")
            return None
        raise ValueError("unserialize: unsupported type %r" % chr(kind))


# 解析失败按「异常类型 + 消息前 40 字」去重：zibll_options 有 175KB，同一处坏数据会
# 每次登录都命中，不能刷日志；但不同失败必须各留一条，否则只修了一种、另一种静默丢失。
_unserialize_warned: set[tuple[str, str]] = set()
_unserialize_warn_lock = threading.Lock()


def _warn_unserialize_once(exc: Exception) -> None:
    key = (type(exc).__name__, str(exc)[:40])
    with _unserialize_warn_lock:
        if key in _unserialize_warned:
            return
        _unserialize_warned.add(key)
    # 只记异常类型与位置信息，不记原始串（可能含站点配置/密钥类内容）
    log.warning("zibll_options 反序列化失败，本次按「无主题配置」处理：%r", exc)


def php_unserialize(raw: Any) -> Any:
    """PHP serialize 字符串 -> Python 对象；解析失败返回 None（调用方按「无配置」处理）。

    不抛异常：一份解析不了的配置只该降级为「没有 VIP 配置」，不能让登录整条链路 500。
    """
    if raw is None:
        return None
    data = raw.encode("utf-8", "surrogatepass") if isinstance(raw, str) else bytes(raw)
    try:
        return _Unserializer(data).parse()
    except (ValueError, IndexError, RecursionError, TypeError) as exc:
        _warn_unserialize_once(exc)
        return None


# ---------------------------------------------------------------- 只读查询


def _fetch_user(login: str) -> Optional[dict[str, Any]]:
    sql = text(
        "SELECT ID AS id, user_login, user_email, display_name "
        f"FROM {WP_PREFIX}users "
        "WHERE user_login = :login OR LOWER(user_email) = LOWER(:login) "
        "LIMIT 1"
    )
    try:
        with get_wp_engine().connect() as conn:
            row = conn.execute(sql, {"login": login}).mappings().first()
    except WpLookupError:
        raise
    except Exception as exc:  # noqa: BLE001 - 连接/权限/语法错误统一按不可用处理
        raise WpLookupError("社区库查询失败") from exc
    if not row:
        return None
    return {
        "id": int(row["id"]),
        "user_login": row["user_login"],
        "user_email": row["user_email"],
        "display_name": row["display_name"] or row["user_login"],
    }


def find_wp_user(login: str) -> Optional[dict[str, Any]]:
    """按登录名精确匹配，或按邮箱（不区分大小写）匹配；找不到返回 None。

    user_login 的相等比较交给库排序规则（WP 默认 utf8mb4 校验规则本身不区分大小写）。
    """
    value = (login or "").strip()
    if not value:
        return None
    return _fetch_user(value)


def email_exists(email: str) -> bool:
    """社区库是否已有该邮箱（不区分大小写）。"""
    value = (email or "").strip()
    if not value:
        return False
    sql = text(
        f"SELECT 1 FROM {WP_PREFIX}users WHERE LOWER(user_email) = LOWER(:email) LIMIT 1"
    )
    try:
        with get_wp_engine().connect() as conn:
            return conn.execute(sql, {"email": value}).first() is not None
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc


def username_exists(username: str) -> bool:
    """社区库是否已有该登录名/昵称（与 Zibll 注册口径一致：登录名或显示名重复都不允许）。"""
    value = (username or "").strip()
    if not value:
        return False
    sql = text(
        f"SELECT 1 FROM {WP_PREFIX}users "
        "WHERE user_login = :name OR display_name = :name OR user_nicename = :name LIMIT 1"
    )
    try:
        with get_wp_engine().connect() as conn:
            return conn.execute(sql, {"name": value}).first() is not None
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc


def _meta_map(user_id: int) -> dict[str, str]:
    sql = text(
        f"SELECT meta_key, meta_value FROM {WP_PREFIX}usermeta "
        "WHERE user_id = :uid AND meta_key IN ('vip_level', 'vip_exp_date')"
    )
    try:
        with get_wp_engine().connect() as conn:
            rows = conn.execute(sql, {"uid": user_id}).fetchall()
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc
    return {str(r[0]): ("" if r[1] is None else str(r[1])) for r in rows}


def zibll_options() -> dict[Any, Any]:
    """Zibll 主题配置（已 unserialize；带 TTL 缓存，避免每次登录重解析 175KB）。"""
    sql = text(
        f"SELECT option_value FROM {WP_PREFIX}options WHERE option_name = 'zibll_options'"
    )
    try:
        with get_wp_engine().connect() as conn:
            row = conn.execute(sql).first()
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc
    if not row or row[0] is None:
        return {}
    raw = row[0]
    key = raw if isinstance(raw, str) else bytes(raw)
    now = time.monotonic()
    with _cache_lock:
        hit = _options_cache.get(key)
        if hit and now - hit[0] < OPTIONS_CACHE_TTL:
            return hit[1]
    parsed = php_unserialize(raw)
    data = parsed if isinstance(parsed, dict) else {}
    with _cache_lock:
        _options_cache[key] = (now, data)
    return data


def _option_flag(opts: dict[Any, Any], name: str) -> bool:
    val = opts.get(name)
    if isinstance(val, bool):
        return val
    if isinstance(val, (int, float)):
        return val != 0
    if isinstance(val, str):
        return val.strip() not in ("", "0", "false", "off")
    return False


def _option_name(opts: dict[Any, Any], name: str) -> Optional[str]:
    val = opts.get(name)
    if isinstance(val, str):
        return val.strip() or None
    return None


def parse_vip_exp(value: Optional[str]) -> tuple[bool, Optional[datetime]]:
    """解析 vip_exp_date：Permanent 或 YYYY-MM-DD 23:59:59（北京时间）。"""
    raw = (value or "").strip()
    if not raw:
        return False, None
    if raw.lower() in ("permanent", "forever", "长期", "永久"):
        return True, None
    for fmt in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M", "%Y-%m-%d"):
        try:
            dt = datetime.strptime(raw, fmt)
        except ValueError:
            continue
        if fmt == "%Y-%m-%d":
            dt = dt.replace(hour=23, minute=59, second=59)
        return True, dt.replace(tzinfo=CST)
    return False, None


def get_vip_info(user_id: int) -> dict[str, Any]:
    """VIP 结论：{vip_level:int, vip_name:str|None, vip_exp_date:str|None}。

    等级 0 / 等级开关关闭 / 已过期 ⇒ 视为无 VIP（vip_level=0、vip_name=None），
    vip_exp_date 仍原样返回，便于客户端显示「已过期」而不是装作没配。
    """
    now = time.monotonic()
    with _cache_lock:
        hit = _vip_cache.get(user_id)
        if hit and now - hit[0] < VIP_CACHE_TTL:
            return dict(hit[1])

    meta = _meta_map(user_id)
    try:
        level = int((meta.get("vip_level") or "0").strip() or 0)
    except ValueError:
        level = 0
    exp_raw = (meta.get("vip_exp_date") or "").strip() or None

    info: dict[str, Any] = {"vip_level": 0, "vip_name": None, "vip_exp_date": exp_raw}
    if level > 0:
        opts = zibll_options()
        enabled = _option_flag(opts, f"pay_user_vip_{level}_s")
        name = _option_name(opts, f"pay_user_vip_{level}_name")
        known, exp_at = parse_vip_exp(exp_raw)
        expired = bool(exp_at is not None and exp_at <= datetime.now(CST))
        if enabled and name and known and not expired:
            info["vip_level"] = level
            info["vip_name"] = name

    with _cache_lock:
        _vip_cache[user_id] = (now, dict(info))
    return info


_AVATAR_EXTERNAL_HOSTS = {
    "gravatar": "https://www.gravatar.com/avatar/",
    "weavatar": "https://weavatar.com/avatar/",
    "cravatar": "https://cn.cravatar.com/avatar/",
    "loli": "https://gravatar.loli.net/avatar/",
    "sep": "https://cdn.sep.cc/avatar/",
    "geekzu": "https://sdn.geekzu.org/avatar/",
    "v2ex": "https://cdn.v2ex.com/gravatar/",
}
_AVATAR_DEFAULT_FALLBACK = "https://xgmfyx.cn/wp-content/themes/zibll/img/avatar-default.png"


def _normalize_avatar_url(raw: Optional[str]) -> str:
    """与 Zibll 头像口径对齐：自定义头像补全协议/域名；空则走默认头像。"""
    value = (raw or "").strip()
    if not value:
        return ""
    value = value.replace("tb.himg.baidu.com", "himg.bdimg.com")
    if value.startswith("//"):
        return "https:" + value
    if value.startswith("http://") or value.startswith("https://"):
        return value
    if value.startswith("/"):
        return "https://xgmfyx.cn" + value
    return value


def get_account_profile(user_id: int, email: str = "") -> dict[str, Any]:
    """社区资料展示字段：积分（usermeta.points）+ 头像 URL（同 Zibll 头像解析顺序）。

    头像顺序：custom_avatar（上传头像）→ avatar_external（外部头像源）→ avatar_default_img。
    生产当前 avatar_upload_s=0 / avatar_external 为空，因此返回站点默认头像原图。
    """
    sql = text(
        f"SELECT meta_key, meta_value FROM {WP_PREFIX}usermeta "
        "WHERE user_id = :uid AND meta_key IN ('points', 'custom_avatar')"
    )
    try:
        with get_wp_engine().connect() as conn:
            rows = conn.execute(sql, {"uid": int(user_id)}).fetchall()
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc
    meta = {str(r[0]): ("" if r[1] is None else str(r[1])) for r in rows}
    try:
        points = int((meta.get("points") or "0").strip() or 0)
    except ValueError:
        points = 0
    avatar = _normalize_avatar_url(meta.get("custom_avatar"))
    if not avatar:
        opts = zibll_options()
        default_img = _option_name(opts, "avatar_default_img") or _AVATAR_DEFAULT_FALLBACK
        external = _option_name(opts, "avatar_external") or ""
        host = _AVATAR_EXTERNAL_HOSTS.get(external)
        if host and email:
            digest = hashlib.sha256(email.strip().lower().encode("utf-8")).hexdigest()
            avatar = host + digest + "?s=96&d=" + urllib.parse.quote(default_img, safe="")
        else:
            avatar = default_img
    return {"avatar_url": avatar, "points": points}


def find_user_by_email(email: str) -> Optional[dict[str, Any]]:
    """按社区邮箱精确查找账号（不区分大小写）；找不到返回 None，库不可用抛 WpLookupError。"""
    value = (email or "").strip()
    if not value:
        return None
    sql = text(
        "SELECT ID AS id, user_login, user_email, display_name "
        f"FROM {WP_PREFIX}users WHERE LOWER(user_email) = LOWER(:email) LIMIT 1"
    )
    try:
        with get_wp_engine().connect() as conn:
            row = conn.execute(sql, {"email": value}).mappings().first()
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc
    return dict(row) if row is not None else None


def list_vip_levels() -> list[dict[str, Any]]:
    """列出 Zibll 配置的会员等级：[{level, name, enabled}]，按 level 升序。

    读取 wp_options.zibll_options 的 pay_user_vip_{n}_name / pay_user_vip_{n}_s；
    等级是否启用与 get_vip_info 判定口径一致（未启用的等级永远不算有效会员）。
    """
    opts = zibll_options()
    levels: list[dict[str, Any]] = []
    seen: set[int] = set()
    for key in opts.keys():
        m = re.match(r"pay_user_vip_(\d+)_name$", str(key))
        if not m:
            continue
        level = int(m.group(1))
        if level <= 0 or level in seen:
            continue
        seen.add(level)
        name = _option_name(opts, f"pay_user_vip_{level}_name") or f"VIP{level}"
        enabled = _option_flag(opts, f"pay_user_vip_{level}_s")
        levels.append({"level": level, "name": name, "enabled": enabled})
    levels.sort(key=lambda x: int(x["level"]))
    return levels


def find_wp_user_by_id(user_id: int) -> Optional[dict[str, Any]]:
    """按 ID 取用户（心跳用；账号被删则返回 None，由调用方按会话失效处理）。"""
    sql = text(
        "SELECT ID AS id, user_login, user_email, display_name "
        f"FROM {WP_PREFIX}users WHERE ID = :uid LIMIT 1"
    )
    try:
        with get_wp_engine().connect() as conn:
            row = conn.execute(sql, {"uid": user_id}).mappings().first()
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc
    if not row:
        return None
    return {
        "id": int(row["id"]),
        "user_login": row["user_login"],
        "user_email": row["user_email"],
        "display_name": row["display_name"] or row["user_login"],
    }


def find_wp_users_by_ids(user_ids: Iterable[int]) -> dict[int, dict[str, Any]]:
    """按 ID 批量取用户（后台设备日志补账号邮箱；一次 IN 查询，不逐条查库）。

    返回 {wp_user_id: {id, user_login, user_email, display_name}}；
    不存在的 ID 不出现在结果里，由调用方回退显示内部 ID。
    """
    ids = sorted({int(uid) for uid in user_ids if uid})
    if not ids:
        return {}
    sql = text(
        "SELECT ID AS id, user_login, user_email, display_name "
        f"FROM {WP_PREFIX}users WHERE ID IN :ids"
    ).bindparams(bindparam("ids", expanding=True))
    try:
        with get_wp_engine().connect() as conn:
            rows = conn.execute(sql, {"ids": ids}).mappings().all()
    except WpLookupError:
        raise
    except Exception as exc:  # noqa: BLE001 - 连接/权限/语法错误统一按不可用处理
        raise WpLookupError("社区库查询失败") from exc
    return {
        int(row["id"]): {
            "id": int(row["id"]),
            "user_login": row["user_login"],
            "user_email": row["user_email"],
            "display_name": row["display_name"] or row["user_login"],
        }
        for row in rows
    }


def password_hash_of(user_id: int) -> Optional[str]:
    sql = text(f"SELECT user_pass FROM {WP_PREFIX}users WHERE ID = :uid LIMIT 1")
    try:
        with get_wp_engine().connect() as conn:
            row = conn.execute(sql, {"uid": user_id}).first()
    except Exception as exc:  # noqa: BLE001
        raise WpLookupError("社区库查询失败") from exc
    return str(row[0]) if row and row[0] else None


def verify_login(login: str, password: str) -> Optional[dict[str, Any]]:
    """校验账号口令；成功返回用户信息，失败返回 None（不区分「无此人/密码错」）。"""
    user = find_wp_user(login)
    if not user:
        wp_check_password(password, dummy_hash())  # 等时：不给「有无此账号」留时间差
        return None
    stored = password_hash_of(user["id"])
    if not stored or not wp_check_password(password, stored):
        return None
    return user


_dummy_hash: Optional[str] = None


def dummy_hash() -> str:
    """固定哑哈希：用户不存在时也走一遍 bcrypt，避免响应时间泄露账号是否存在。"""
    global _dummy_hash
    if _dummy_hash is None:
        _dummy_hash = wp_hash_password("wp-auth-dummy-password")
    return _dummy_hash


# ---------------------------------------------------------------- 原生注册（借 WordPress CLI）
# 社区库账号对 starlight_mod 只有 SELECT；注册/发信由 PHP CLI 以 www 身份加载 WordPress 完成：
# wp_create_user 自带口令哈希与 Zibll 注册钩子（积分/等级），wp_mail 复用 Zibll 的 QQ SMTP。
# 口令只放 stdin JSON，绝不出现在 argv / 日志里。

_WP_ACCOUNT_CLI = os.path.join(os.path.dirname(os.path.abspath(__file__)), "wp_account_cli.php")


def _call_wp_account(action: str, **fields: Any) -> dict[str, Any]:
    settings = get_settings()
    php_bin = (getattr(settings, "wp_php_bin", "") or "").strip() or "/www/server/php/83/bin/php"
    env = os.environ.copy()
    wp_load = (getattr(settings, "wp_load_path", "") or "").strip()
    if wp_load:
        env["STARRY_WP_LOAD"] = wp_load
    payload = {"action": action}
    payload.update(fields)
    try:
        proc = subprocess.run(
            [php_bin, _WP_ACCOUNT_CLI],
            input=json.dumps(payload, ensure_ascii=False),
            capture_output=True,
            text=True,
            timeout=30,
            env=env,
        )
    except Exception as exc:  # noqa: BLE001 - 缺 PHP/超时/启动失败都按暂不可用
        log.warning("WP account CLI failed action=%s err=%s", action, type(exc).__name__)
        return {"ok": False, "code": "unavailable", "message": "社区服务暂不可用，请稍后重试"}
    out = (proc.stdout or "").strip()
    obj: Any = None
    for line in reversed(out.splitlines()):
        line = line.strip()
        if line.startswith("{"):
            try:
                obj = json.loads(line)
                break
            except ValueError:
                continue
    if not isinstance(obj, dict):
        log.warning(
            "WP account CLI bad output action=%s rc=%s stderr=%s",
            action, proc.returncode, (proc.stderr or "")[:160],
        )
        return {"ok": False, "code": "unavailable", "message": "社区服务暂不可用，请稍后重试"}
    obj.setdefault("ok", False)
    return obj


def send_register_email(email: str, code: str) -> dict[str, Any]:
    """通过 WordPress wp_mail（Zibll SMTP）发送注册验证码；返回 {ok, code?, message?}。"""
    return _call_wp_account("send_code", email=email, code=code)


def create_wp_user(username: str, email: str, password: str, ip: Optional[str] = None) -> dict[str, Any]:
    """调用 WordPress wp_create_user 创建社区账号；返回 {ok, user_id?} 或失败码。"""
    return _call_wp_account("create_user", username=username, email=email, password=password, ip=ip or "")
