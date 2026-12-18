from __future__ import annotations

import hashlib
import hmac
import json
import logging
import re
import secrets
import string
import threading
from datetime import timedelta, timezone
from typing import Any, Optional

from fastapi import HTTPException
from sqlalchemy import and_, or_
from sqlalchemy.orm import Session

from ..config import get_settings
from ..deviceid import is_valid_device_id
from . import wp_auth
from .events import record_auth_event, record_guest_seen
from .presence import (
    clear_account_presence,
    clear_card_presence,
    guest_seen_due,
    touch_presence,
)
from ..models import (
    Announcement,
    CardDevice,
    CardKey,
    EmailVerificationCode,
    FeatureFlag,
    Game,
    OnlinePresence,
    SessionToken,
    ToastMessage,
    game_auth_mode,
)
from ..native_menu_models import NativeMenuGame
from ..security import add_duration, utcnow
from ..security_guard import client_ip
from .grant_service import (GrantSigningError, compute_feat_mask,
                            ensure_grant_signing_ready, mint_grant_v2_or_raise)

log = logging.getLogger(__name__)


def _grant_http_error(exc: Exception) -> HTTPException:
    """签名层异常 → 对外只给通用文案（不拼异常细节），细节仅进服务端日志。"""
    log.warning("授权票签发失败：%s", exc)
    return HTTPException(503, "授权票签发失败，请稍后重试")


def _require_signing_ready() -> None:
    """签发前置检查：缺私钥时在写库之前就拒绝（fail closed）。"""
    try:
        ensure_grant_signing_ready()
    except GrantSigningError as exc:
        raise _grant_http_error(exc) from exc


def _issue_menu_grant(db, *, device_id, game_id, boot, token, offline_cache_seconds) -> str:
    """v2 授权票唯一签发入口；缺私钥或签名失败一律 503，不返回 None。"""
    try:
        return mint_grant_v2_or_raise(
            device_id=device_id,
            game_id=game_id,
            offline_cache_seconds=offline_cache_seconds,
            feat_mask=compute_feat_mask(
                db, game_id, menu_enabled=bool(boot.get("menu_enabled", True))
            ),
            token=token,
        )
    except GrantSigningError as exc:
        # 未提交的事务整体回滚：不留新绑定/会话，也不延长既有会话或刷 presence
        db.rollback()
        raise _grant_http_error(exc) from exc


def _gen_key(prefix: str = "SG", length: int = 16) -> str:
    alphabet = string.ascii_uppercase + string.digits
    body = "".join(secrets.choice(alphabet) for _ in range(length))
    return f"{prefix}-{body[:4]}-{body[4:8]}-{body[8:12]}-{body[12:16]}"


def generate_card_keys(db: Session, count: int, prefix: str, **fields) -> list[CardKey]:
    created: list[CardKey] = []
    for _ in range(count):
        for _attempt in range(8):
            code = _gen_key(prefix=prefix)
            if not db.query(CardKey).filter(CardKey.key_code == code).first():
                break
        else:
            raise HTTPException(500, "卡密生成冲突，请重试")
        card = CardKey(key_code=code, **fields)
        db.add(card)
        created.append(card)
    db.commit()
    for c in created:
        db.refresh(c)
    return created


CUSTOM_KEY_RE = re.compile(r"^[A-Za-z0-9_-]{4,64}$")
MAX_LEGACY_DEVICE_IDS = 16


def _normalize_legacy_device_ids(raw: Optional[list[str]]) -> list[str]:
    """清洗客户端迁移候选：去重、截断、忽略非法项，不把输入异常升级成登录失败。"""
    out: list[str] = []
    seen: set[str] = set()
    for item in raw or []:
        if not isinstance(item, str):
            continue
        value = item.strip()
        if not value or len(value) > 128 or value in seen:
            continue
        seen.add(value)
        out.append(value)
        if len(out) >= MAX_LEGACY_DEVICE_IDS:
            break
    return out


def _load_legacy_device_ids(card: CardKey) -> list[str]:
    raw = card.legacy_device_ids
    if not raw:
        return []
    try:
        data = json.loads(raw)
    except (TypeError, ValueError):
        return []
    if not isinstance(data, list):
        return []
    return _normalize_legacy_device_ids(data)


def _store_legacy_device_ids(card: CardKey, ids: list[str]) -> None:
    clean = _normalize_legacy_device_ids(ids)
    card.legacy_device_ids = (
        json.dumps(clean, ensure_ascii=True, separators=(",", ":")) if clean else None
    )


def device_limit(card: CardKey) -> int:
    """设备上限：0=不限台数；其余=最多可绑台数（旧数据/异常值按 1 台处理）。"""
    try:
        n = int(getattr(card, "max_devices", 1) or 0)
    except (TypeError, ValueError):
        return 1
    return max(n, 0)


def load_card_devices(db: Session, card: CardKey) -> list[CardDevice]:
    """该卡已绑定设备（按绑定时间升序，首绑在前）。

    老数据惰性回填：有 card.device_id 但还没有设备行时，把它登记成第一台。
    """
    rows = (
        db.query(CardDevice)
        .filter(CardDevice.card_id == card.id)
        .order_by(CardDevice.bound_at.asc(), CardDevice.id.asc())
        .all()
    )
    if not rows and card.device_id:
        row = CardDevice(card_id=card.id, device_id=card.device_id, last_seen_at=utcnow())
        db.add(row)
        db.flush()
        rows = [row]
    return rows


def count_card_devices(db: Session, card: CardKey) -> int:
    return db.query(CardDevice).filter(CardDevice.card_id == card.id).count()


def purge_card_devices(db: Session, card_id: int) -> int:
    """删除卡密时清理绑定行（card_devices 无外键级联，必须显式删）。"""
    return (
        db.query(CardDevice)
        .filter(CardDevice.card_id == card_id)
        .delete(synchronize_session=False)
    )


def sync_primary_device(db: Session, card: CardKey) -> None:
    """同步兼容字段 card.device_id = 最早绑定的一台（无设备时清空）。

    客户端与旧后台只认 device_bound / can_unbind，这两个由本字段派生，
    因此多设备下仍然语义正确：只要还有设备绑定即（可解绑）。
    """
    row = (
        db.query(CardDevice)
        .filter(CardDevice.card_id == card.id)
        .order_by(CardDevice.bound_at.asc(), CardDevice.id.asc())
        .first()
    )
    card.device_id = row.device_id if row else None


def _match_drift_device(
    card: CardKey,
    rows: list[CardDevice],
    device_id: str,
    legacy_device_ids: Optional[list[str]],
) -> Optional[str]:
    """识别「同一台机器换了号」：自报历史候选命中卡内已绑设备时返回那个旧号。

    命中就原位换号、不占新名额（云机 SSAID 漂移靠这条，否则一台机会吃掉 N 个名额）。
    """
    ids = [r.device_id for r in rows]
    for cand in _normalize_legacy_device_ids(legacy_device_ids):
        if cand in ids and cand != device_id:
            return cand
    known = _load_legacy_device_ids(card)
    for cand in known:
        if cand in ids and cand != device_id:
            return cand
    # 单设备卡沿用旧语义：新号曾在本卡历史候选里即视为同一台（旧客户端可能不带上报列表）
    if len(rows) <= 1 and rows and device_id in known:
        return rows[0].device_id
    return None


def _authorize_device_binding(
    db: Session,
    card: CardKey,
    device_id: str,
    legacy_device_ids: Optional[list[str]],
) -> tuple[str, Optional[str]]:
    """登录前的设备资格校验（只读，不写库）。

    返回 (kind, old_id)：same=本机已在卡内；drift=本机是已绑设备的漂移新号
    （old_id=被替换的旧号，不占新名额）；new=新设备（名额已确认可用）。
    名额已满且既非 same 也非 drift ⇒ 403，**不顶替任何已绑定设备**。
    """
    rows = load_card_devices(db, card)
    ids = [r.device_id for r in rows]
    if device_id in ids:
        return "same", None
    drift_old = _match_drift_device(card, rows, device_id, legacy_device_ids)
    if drift_old:
        return "drift", drift_old
    limit = device_limit(card)
    if limit and len(rows) >= limit:
        raise HTTPException(
            403, f"卡密绑定设备已达上限（{limit} 台），请先在原设备解绑或联系管理员"
        )
    return "new", None


def _apply_device_binding(
    db: Session,
    card: CardKey,
    device_id: str,
    kind: str,
    old_id: Optional[str],
) -> None:
    """把登录判定的结果落库；次数检查通过后才调用，避免留下半绑定状态。"""
    if kind == "same":
        row = (
            db.query(CardDevice)
            .filter(CardDevice.card_id == card.id, CardDevice.device_id == device_id)
            .first()
        )
        if row:
            row.last_seen_at = utcnow()
    elif kind == "drift" and old_id:
        row = (
            db.query(CardDevice)
            .filter(CardDevice.card_id == card.id, CardDevice.device_id == old_id)
            .first()
        )
        if row:
            row.device_id = device_id
            row.last_seen_at = utcnow()
        known = _load_legacy_device_ids(card)
        _store_legacy_device_ids(
            card, [old_id] + [x for x in known if x != device_id and x != old_id]
        )
    else:
        db.add(CardDevice(card_id=card.id, device_id=device_id, last_seen_at=utcnow()))
        db.flush()
    sync_primary_device(db, card)


def normalize_custom_keys(raw_keys: list[str]) -> list[str]:
    """自定义卡密归一化：容忍行内空格/逗号/中文分号分隔，清洗空白。
    不去重、不查库——批内重复与库内重复都交给 create_custom_card_keys 整批拒绝。"""
    cleaned: list[str] = []
    for raw in raw_keys:
        for part in re.split(r"[\s,，;；]+", str(raw).strip()):
            part = part.strip()
            if part:
                cleaned.append(part)
    return cleaned


def create_custom_card_keys(db: Session, codes: list[str], **fields) -> list[CardKey]:
    """按输入原样创建卡密。整批拒绝语义：格式非法 / 批内重复 / 与库中重复都直接 400。"""
    if not codes:
        raise HTTPException(400, "请输入卡密")
    if len(codes) > 500:
        raise HTTPException(400, "单次最多 500 条")
    bad = [k for k in codes if not CUSTOM_KEY_RE.fullmatch(k)]
    if bad:
        raise HTTPException(400, f"卡密格式不正确（限字母/数字/-/_，4~64位）：{'、'.join(bad[:10])}")
    in_batch_dup = sorted({k for k in codes if codes.count(k) > 1})
    if in_batch_dup:
        raise HTTPException(400, f"以下卡密在输入中重复：{'、'.join(in_batch_dup[:10])}")
    existing = {k.key_code for k in db.query(CardKey).filter(CardKey.key_code.in_(codes)).all()}
    dup = [k for k in codes if k in existing]
    if dup:
        raise HTTPException(400, f"以下卡密已存在：{'、'.join(dup[:10])}")
    created: list[CardKey] = []
    for code in codes:
        card = CardKey(key_code=code, **fields)
        db.add(card)
        created.append(card)
    db.commit()
    for c in created:
        db.refresh(c)
    return created


def card_allows_game(card: CardKey, game_id: str) -> bool:
    if card.scope == "global":
        return True
    return card.game_id == game_id


def refresh_card_status(card: CardKey) -> None:
    """状态派生（2026-09-06）：banned=人工钉死、unused=未激活，两者不由时间/次数改写；
    active/expired/exhausted 由 到期时间+次数 实时推导，条件解除自动恢复正常。"""
    now = utcnow()
    if card.status in ("banned", "unused"):
        return
    if card.max_uses > 0 and card.used_count >= card.max_uses:
        card.status = "exhausted"
        return
    if card.expire_at is not None:
        exp = card.expire_at
        if exp.tzinfo is None:
            from datetime import timezone

            exp = exp.replace(tzinfo=timezone.utc)
        if exp <= now:
            card.status = "expired"
            return
    if card.status in ("expired", "exhausted"):
        # 过期被延期 / 用尽被减次数（或加次数上限）→ 条件解除，自动恢复正常
        card.status = "active"


def ensure_card_usable(card: CardKey, game_id: str) -> None:
    refresh_card_status(card)
    if not card_allows_game(card, game_id):
        raise HTTPException(403, "此卡密不适用于当前游戏")
    if card.status == "banned":
        raise HTTPException(403, "卡密已被封禁")
    if card.status == "expired":
        raise HTTPException(403, "卡密已过期")
    if card.status == "exhausted":
        raise HTTPException(403, "卡密次数已用尽")


def revoke_card_sessions(db: Session, card_id: int) -> int:
    """吊销该卡密下全部有效会话（封禁/到期/解绑/删除时调用）。"""
    return (
        db.query(SessionToken)
        .filter(SessionToken.card_id == card_id, SessionToken.revoked.is_(False))
        .update({"revoked": True})
    )


def activate_if_needed(card: CardKey) -> bool:
    """返回是否本次新激活。

    2026-11-12 修复「手设到期时间被首次激活覆盖」：旧逻辑只要 status=='unused'
    或 activated_at 为空就 expire_at = now + 卡种时长，会把后台手设的到期时间
    （例：设到 11-13 00:00）压成 now+1 天，表现为提前一两天到期。现口径：
    - 只有 expire_at 为空时才按卡种默认时长从 now 计算；永久/次数卡不主动生成到期，
      但若后台显式给永久/次数卡设了到期时间，同样按「显式优先」保留，不清成 NULL；
    - 已有 expire_at（后台手设、已延期、已过期）一律不覆盖，不自动续期；
    - activated_at 已有值时不改写；已过期（含手设过去时间）激活后仍判过期。
    """
    if card.status == "banned":
        return False
    if card.status != "unused" and card.activated_at is not None:
        return False
    now = utcnow()
    # 先判过期、后写字段：过期卡直接拒绝且不改任何属性（调用方异常路径不 commit，
    # 库内 status/expire_at 保持原值），避免"先置 active 再抛"留下半改状态。
    exp = card.expire_at
    if exp is not None:
        if exp.tzinfo is None:
            exp = exp.replace(tzinfo=timezone.utc)
        if exp <= now:
            raise HTTPException(403, "卡密已过期")
    if card.activated_at is None:
        card.activated_at = now
    if card.expire_at is None and card.duration_type != "count":
        card.expire_at = add_duration(now, card.duration_type)
    card.status = "active"
    return True


def login_card(
    db: Session,
    card_key: str,
    game_id: str,
    device_id: str,
    legacy_device_ids: Optional[list[str]] = None,
    request: Any = None,
) -> dict[str, Any]:
    settings = get_settings()
    # 设备号形态校验：不合法直接拒绝（客户端只会发 dev_+32/40 位十六进制）。
    # 这里放在业务最前面，避免污染 card_devices / presence，也让审计能记到明确原因。
    if not is_valid_device_id(device_id):
        raise HTTPException(400, "设备标识无效")
    _require_signing_ready()
    card = (
        db.query(CardKey)
        .filter(CardKey.key_code == card_key.strip())
        .with_for_update()
        .first()
    )
    if not card:
        raise HTTPException(404, "卡密不存在")

    ensure_card_usable(card, game_id)

    # 先验证设备资格但不写库；后面次数检查失败时不能留下半绑定状态。
    bind_kind, migration_from = _authorize_device_binding(
        db, card, device_id, legacy_device_ids
    )

    freshly_activated = activate_if_needed(card)

    # 次数：每次登录扣 1（含纯 count 卡，以及 max_uses>0 的时长卡）
    if card.max_uses > 0 or card.duration_type == "count":
        # 纯 count 若 max_uses=0 不合理，默认按 1 次处理不合适；要求 max_uses>0
        if card.duration_type == "count" and card.max_uses <= 0:
            raise HTTPException(400, "次数卡未配置可用次数")
        if card.max_uses > 0:
            if card.used_count >= card.max_uses:
                card.status = "exhausted"
                db.commit()
                raise HTTPException(403, "卡密次数已用尽")
            card.used_count += 1
            if card.used_count >= card.max_uses:
                card.status = "exhausted"

    # 次数检查已通过：落设备绑定（新设备占一个名额；漂移只换号不占名额）
    _apply_device_binding(db, card, device_id, bind_kind, migration_from)

    if migration_from:
        # 主绑定迁移后旧设备会话全部失效，旧在线行不再挂这张卡。
        revoke_card_sessions(db, card.id)
        # 显式解除旧设备关联（保留在线行，只清 card_id/verified，不把游客写成脏状态）
        clear_card_presence(db, card.id)
    else:
        # 撤销同设备旧会话
        db.query(SessionToken).filter(
            SessionToken.device_id == device_id,
            SessionToken.game_id == game_id,
            SessionToken.revoked.is_(False),
        ).update({"revoked": True})

    token = secrets.token_urlsafe(32)
    expires_at = utcnow() + timedelta(minutes=settings.access_token_expire_minutes)
    session = SessionToken(
        token=token,
        card_id=card.id,
        game_id=game_id,
        device_id=device_id,
        expires_at=expires_at,
        last_seen_at=utcnow(),
    )
    db.add(session)
    _upsert_presence(db, game_id, device_id, card.id)
    # 先签票、后落库：签发失败整体回滚，不留绑定/会话/presence
    boot = build_bootstrap(db, game_id, logged_in=True)
    grant2 = _issue_menu_grant(
        db,
        device_id=device_id,
        game_id=game_id,
        boot=boot,
        token=token,
        offline_cache_seconds=settings.offline_cache_seconds,
    )
    db.commit()
    db.refresh(card)

    from .events import record_auth_event

    if migration_from:
        record_auth_event(
            db,
            "device_migrate",
            game_id=game_id,
            device_id=device_id,
            card_id=card.id,
            detail=f"{migration_from} -> {device_id}",
            result="ok",
            identity="card",
            request=request,
        )
    # detail 只放内部标识：卡密明文不得入库（历史行已存在，脱敏属独立写操作）
    if freshly_activated:
        record_auth_event(
            db, "activate", game_id=game_id, device_id=device_id, card_id=card.id,
            detail=f"card#{card.id}", result="ok", identity="card", request=request,
        )
    record_auth_event(
        db, "login_ok", game_id=game_id, device_id=device_id, card_id=card.id,
        detail=f"card#{card.id}", result="ok", identity="card", request=request,
    )

    return {
        "token": token,
        "expires_at": expires_at.isoformat(),
        "offline_cache_seconds": settings.offline_cache_seconds,
        "card": serialize_card_public(card, device_count=count_card_devices(db, card)),
        "bootstrap": boot,
        "grant2": grant2,
    }


# ---------------------------------------------------------------- 社区账号（account）
# 2026-12-01（lead 定）：games.auth_mode='account' 的游戏用社区账号（星光后台直读 WordPress 库）
# 登录。设备口径：**不绑定设备指纹**（一个账号可以在任意设备登录），但会话 token 与登录时的
# device_id 绑定 —— 心跳仍校验设备号，token 被复制到别的机器用不了；换机需重新登录。
# 同一账号同时只允许 1 台在线（第 2 台登录撤销旧会话）。
ACCOUNT_BAD_CREDENTIALS = "用户名或密码错误"
ACCOUNT_AUTH_DISABLED = "该游戏未开启账号登录"
ACCOUNT_KICKED = "账号已在其他设备登录，本机会话已失效"
ACCOUNT_UNAVAILABLE = "账号服务暂不可用，请稍后重试"


def _account_payload(
    wp_user_id: int,
    user_login: str,
    display_name: Optional[str],
    email: Optional[str],
    vip: dict[str, Any],
    profile: dict[str, Any],
) -> dict[str, Any]:
    """账号信息公开部分（不含任何凭证；VIP 结论每次重新读，过期即降级）。"""
    return {
        "wp_user_id": int(wp_user_id),
        "username": user_login,
        "display_name": display_name or user_login,
        "email": email or "",
        "avatar_url": profile.get("avatar_url") or "",
        "points": int(profile.get("points") or 0),
        "vip_level": int(vip.get("vip_level") or 0),
        "vip_name": vip.get("vip_name"),
        "vip_exp_date": vip.get("vip_exp_date"),
    }


def _revoke_account_sessions(db: Session, wp_user_id: int) -> int:
    """撤销该社区账号下全部未撤销会话（单设备在线：新登录顶掉旧登录）。"""
    return (
        db.query(SessionToken)
        .filter(
            SessionToken.wp_user_id == wp_user_id,
            SessionToken.revoked.is_(False),
        )
        .update({"revoked": True}, synchronize_session=False)
    )


def _native_menu_game(db: Session, game_id: str) -> NativeMenuGame | None:
    return db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()


def _account_login_allowed(db: Session, game_id: str) -> bool:
    """账号身份能力（登录/注册/账号心跳）是否允许。

    新 mod 菜单游戏：只看 native_menu_games.enabled；auth_mode 仅控制客户端「功能是否要求登录」，
    不再关闭账号身份能力（2026-12-19 拆分：off=免登录模式也允许自愿登录社区账号）。
    无新记录时回退旧 games 表，沿用旧规则 auth_mode == "account"。
    """
    native = _native_menu_game(db, game_id)
    if native is not None:
        return bool(native.enabled)
    game = db.query(Game).filter(Game.game_id == game_id).first()
    return game is not None and bool(game.enabled) and game_auth_mode(game) == "account"


def login_account(
    db: Session,
    username: str,
    password: str,
    game_id: str,
    device_id: str,
    request: Any = None,
) -> dict[str, Any]:
    """社区账号登录（新菜单为已启用游戏；旧游戏沿用 auth_mode='account' 规则）。

    新菜单 auth_mode 仅决定客户端功能是否要求登录，不影响本接口的账号身份能力。

    与 login_card 返回结构对齐：card=None，账号信息放 account。
    凭证错误统一 401 ACCOUNT_BAD_CREDENTIALS（不区分用户不存在/密码错，防枚举）。

    设备口径：**不绑定设备指纹**——不写 card_devices、不做换机判定；但会话 token 与
    本次登录的 device_id 绑定，heartbeat 会校验设备号（token 被复制到别的机器用不了），
    换机必须重新登录。单设备在线由「新登录撤销同账号旧会话」保证。
    """
    settings = get_settings()
    if not is_valid_device_id(device_id):
        raise HTTPException(400, "设备标识无效")
    _require_signing_ready()

    if not _account_login_allowed(db, game_id):
        # 旧 games 未启用账号模式，或 native_menu_games 未登记/已停用：拒绝账号登录
        record_auth_event(
            db,
            "login_fail",
            game_id=game_id,
            device_id=device_id,
            result="deny",
            reason="account_auth_disabled",
            identity="account",
            request=request,
        )
        raise HTTPException(403, ACCOUNT_AUTH_DISABLED)

    login = (username or "").strip()
    try:
        user = wp_auth.find_wp_user(login)
        stored = wp_auth.password_hash_of(user["id"]) if user else None
        ok = wp_auth.wp_check_password(password or "", stored or wp_auth.dummy_hash())
        if not user or not stored or not ok:
            record_auth_event(
                db,
                "login_fail",
                game_id=game_id,
                device_id=device_id,
                wp_user_id=int(user["id"]) if user else None,
                detail=("wp#%d" % int(user["id"])) if user else None,
                result="deny",
                reason="bad_credentials",
                identity="account",
                request=request,
            )
            raise HTTPException(401, ACCOUNT_BAD_CREDENTIALS)
        vip = wp_auth.get_vip_info(int(user["id"]))
        profile = wp_auth.get_account_profile(int(user["id"]), user.get("user_email") or "")
    except wp_auth.WpLookupError as exc:
        log.warning("社区库不可用：%s", exc)
        raise HTTPException(503, ACCOUNT_UNAVAILABLE) from exc

    uid = int(user["id"])
    token = secrets.token_urlsafe(32)
    expires_at = utcnow() + timedelta(minutes=settings.access_token_expire_minutes)
    # 单设备在线：先撤掉该账号的全部旧会话（含同设备重复登录）
    _revoke_account_sessions(db, uid)
    # 旧设备的在线行同步降级为游客：否则 token 已撤销但 presence 仍是 account，
    # 看板会继续把旧设备算成「账号在线」（2026-12-04）。
    clear_account_presence(db, uid, keep_game_id=game_id, keep_device_id=device_id)
    db.query(SessionToken).filter(
        SessionToken.device_id == device_id,
        SessionToken.game_id == game_id,
        SessionToken.revoked.is_(False),
    ).update({"revoked": True})
    session = SessionToken(
        token=token,
        card_id=None,
        wp_user_id=uid,
        wp_username=user["user_login"],
        game_id=game_id,
        device_id=device_id,
        expires_at=expires_at,
        last_seen_at=utcnow(),
    )
    db.add(session)
    touch_presence(db, game_id, device_id, wp_user_id=uid, verified=True)
    # 先签票、后落库：签发失败整体回滚，不留会话/presence
    boot = build_bootstrap(db, game_id, logged_in=True)
    grant2 = _issue_menu_grant(
        db,
        device_id=device_id,
        game_id=game_id,
        boot=boot,
        token=token,
        offline_cache_seconds=settings.offline_cache_seconds,
    )
    db.commit()
    record_auth_event(
        db,
        "login_ok",
        game_id=game_id,
        device_id=device_id,
        wp_user_id=uid,
        detail=f"wp#{uid}",
        result="ok",
        identity="account",
        request=request,
    )
    return {
        "token": token,
        "expires_at": expires_at.isoformat(),
        "offline_cache_seconds": settings.offline_cache_seconds,
        "card": None,
        "account": _account_payload(
            uid, user["user_login"], user.get("display_name"),
            user.get("user_email") or "", vip, profile,
        ),
        "bootstrap": boot,
        "grant2": grant2,
    }


def _heartbeat_account(
    db: Session,
    session: SessionToken,
    device_id: str,
    request: Any = None,
) -> dict[str, Any]:
    """账号会话的心跳：重新读 VIP（过期即降级），不涉及卡密与设备绑定。"""
    settings = get_settings()
    if not _account_login_allowed(db, session.game_id):
        session.revoked = True
        db.commit()
        raise HTTPException(403, ACCOUNT_AUTH_DISABLED)
    uid = int(session.wp_user_id)
    try:
        user = wp_auth.find_wp_user_by_id(uid)
        if user is None:
            raise HTTPException(401, "账号不存在，请重新登录")
        vip = wp_auth.get_vip_info(uid)
        profile = wp_auth.get_account_profile(uid, user.get("user_email") or "")
    except wp_auth.WpLookupError as exc:
        # 社区库故障不踢人：会话保留，客户端下次心跳再试（fail closed 只针对放行）
        log.warning("社区库不可用：%s", exc)
        raise HTTPException(503, ACCOUNT_UNAVAILABLE) from exc
    now = utcnow()
    session.last_seen_at = now
    session.expires_at = now + timedelta(minutes=settings.access_token_expire_minutes)
    touch_presence(db, session.game_id, device_id, wp_user_id=uid, verified=True)
    boot = build_bootstrap(db, session.game_id, logged_in=True)
    grant2 = _issue_menu_grant(
        db,
        device_id=device_id,
        game_id=session.game_id,
        boot=boot,
        token=session.token,
        offline_cache_seconds=settings.offline_cache_seconds,
    )
    db.commit()
    return {
        "token": session.token,
        "expires_at": session.expires_at.isoformat(),
        "offline_cache_seconds": settings.offline_cache_seconds,
        "card": None,
        "account": _account_payload(
            uid, user["user_login"], user.get("display_name"),
            user.get("user_email") or "", vip, profile,
        ),
        "bootstrap": boot,
        "grant2": grant2,
        "authorized": True,
    }


# ---------------------------------------------------------------- 原生注册 / 发验证码
_REGISTER_PURPOSE = "register"
_REGISTER_CODE_TTL_SECONDS = 300
_REGISTER_CODE_COOLDOWN_SECONDS = 60
_REGISTER_CODE_MAX_PER_IP_10MIN = 20
_REGISTER_CODE_MAX_ATTEMPTS = 5
_REGISTER_LOCK = threading.Lock()
_USERNAME_FORBIDDEN = {'"', "'", '<', '>', '&', chr(92)}
_USERNAME_EMAIL_RE = re.compile(r"^[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}$")
_QQ_EMAIL_RE = re.compile(r"^[A-Za-z0-9._%+-]+@qq\.com$", re.IGNORECASE)
_PHONE_RE = re.compile(r"^1\d{10}$")
_REGISTER_PASSWORD_RE = re.compile(r"^[A-Za-z0-9+\-*/]+$")
_REGISTER_COMMON_PASSWORDS = {
    "abc12345", "abc123456", "abcd1234", "12345678", "123456789", "1234567890",
    "password", "password1", "qwerty123", "qwe12345", "a1234567", "a12345678",
    "11111111", "88888888", "admin123", "1q2w3e4r", "iloveyou", "00000000",
}


def _utc_aware(value):
    if value is None:
        return None
    return value if value.tzinfo is not None else value.replace(tzinfo=timezone.utc)


def _register_code_hash(email: str, code: str) -> str:
    key = (get_settings().secret_key or "").encode("utf-8")
    message = f"{_REGISTER_PURPOSE}:{email}:{code}".encode("utf-8")
    return hmac.new(key, message, hashlib.sha256).hexdigest()


def validate_register_username(raw: Any) -> Optional[str]:
    """与客户端 AccountRules.validateUsername 同口径。"""
    value = (raw or "").strip()
    if not value:
        return "请输入用户名"
    if len(value) < 2 or len(value) > 18:
        return "用户名需要 2~18 个字"
    for ch in value:
        if ch in _USERNAME_FORBIDDEN:
            return "用户名不能包含引号、尖括号、& 或反斜杠"
    if _USERNAME_EMAIL_RE.match(value):
        return "用户名不能是邮箱"
    if _PHONE_RE.match(value):
        return "用户名不能是手机号"
    return None


def validate_register_password(username: Any, password: Any) -> Optional[str]:
    """与 WordPress 社区站（Zibll）一致：至少 6 位，不限制字符类型/复杂度；上限 128 与接口一致。"""
    pwd = password or ""
    if not pwd:
        return "请输入登录密码"
    if len(pwd) < 6 or len(pwd) > 128:
        return "密码需要 6~128 位"
    return None


def validate_register_email(raw: Any) -> Optional[str]:
    value = (raw or "").strip().lower()
    if not value:
        return "请输入 QQ 邮箱"
    if not _QQ_EMAIL_RE.match(value):
        return "仅支持 QQ 邮箱（@qq.com）"
    return None


def validate_register_code(raw: Any) -> Optional[str]:
    value = (raw or "").strip()
    if not value:
        return "请输入邮箱验证码"
    if not re.match(r"^\d{6}$", value):
        return "验证码为 6 位数字"
    return None


def _require_account_game(db: Session, game_id: str) -> Any:
    if not _account_login_allowed(db, game_id):
        raise HTTPException(403, ACCOUNT_AUTH_DISABLED)
    return True


def send_register_code(db: Session, email_raw: str, request: Any = None) -> dict[str, Any]:
    """发送注册邮箱验证码：QQ 邮箱、60 秒冷却、同 IP 10 分钟上限，只存 HMAC 哈希。"""
    email = (email_raw or "").strip().lower()
    error = validate_register_email(email)
    if error:
        raise HTTPException(400, error)
    try:
        if wp_auth.email_exists(email):
            raise HTTPException(400, "该邮箱已注册，请登录")
    except wp_auth.WpLookupError as exc:
        log.warning("社区库不可用：%s", exc)
        raise HTTPException(503, ACCOUNT_UNAVAILABLE) from exc

    now = utcnow()
    latest = (
        db.query(EmailVerificationCode)
        .filter(
            EmailVerificationCode.email == email,
            EmailVerificationCode.purpose == _REGISTER_PURPOSE,
        )
        .order_by(EmailVerificationCode.id.desc())
        .first()
    )
    if latest is not None and latest.created_at is not None:
        elapsed = (now - _utc_aware(latest.created_at)).total_seconds()
        if elapsed < _REGISTER_CODE_COOLDOWN_SECONDS:
            raise HTTPException(429, "验证码发送过于频繁，请稍后再试")

    ip = client_ip(request) if request is not None else None
    if ip:
        since = now - timedelta(minutes=10)
        recent = (
            db.query(EmailVerificationCode)
            .filter(EmailVerificationCode.ip == ip)
            .order_by(EmailVerificationCode.id.desc())
            .limit(100)
            .all()
        )
        used = sum(
            1 for row in recent
            if row.created_at is not None and _utc_aware(row.created_at) >= since
        )
        if used >= _REGISTER_CODE_MAX_PER_IP_10MIN:
            raise HTTPException(429, "请求过于频繁，请稍后再试")

    code = f"{secrets.randbelow(1000000):06d}"
    db.query(EmailVerificationCode).filter(
        EmailVerificationCode.email == email,
        EmailVerificationCode.purpose == _REGISTER_PURPOSE,
        EmailVerificationCode.used_at.is_(None),
    ).update({"used_at": now}, synchronize_session=False)
    row = EmailVerificationCode(
        email=email,
        purpose=_REGISTER_PURPOSE,
        code_hash=_register_code_hash(email, code),
        expires_at=now + timedelta(seconds=_REGISTER_CODE_TTL_SECONDS),
        ip=ip,
    )
    db.add(row)
    db.commit()
    sent = wp_auth.send_register_email(email, code)
    if not sent.get("ok"):
        db.delete(row)
        db.commit()
        raise HTTPException(503, sent.get("message") or "验证码发送失败，请稍后重试")
    return {"email": email, "expires_in": _REGISTER_CODE_TTL_SECONDS}


def _load_register_code(db: Session, email: str, code: str, now: Any) -> EmailVerificationCode:
    row = (
        db.query(EmailVerificationCode)
        .filter(
            EmailVerificationCode.email == email,
            EmailVerificationCode.purpose == _REGISTER_PURPOSE,
            EmailVerificationCode.used_at.is_(None),
        )
        .order_by(EmailVerificationCode.id.desc())
        .first()
    )
    if row is None:
        raise HTTPException(400, "请先获取邮箱验证码")
    if int(row.attempts or 0) >= _REGISTER_CODE_MAX_ATTEMPTS:
        raise HTTPException(400, "验证码错误次数过多，请重新获取")
    if row.expires_at is None or _utc_aware(row.expires_at) <= now:
        raise HTTPException(400, "验证码已过期，请重新获取")
    if not hmac.compare_digest(row.code_hash or "", _register_code_hash(email, code)):
        row.attempts = int(row.attempts or 0) + 1
        db.commit()
        raise HTTPException(400, "验证码错误")
    return row


def register_account(
    db: Session,
    username: str,
    email: str,
    code: str,
    password: str,
    game_id: str,
    device_id: str,
    request: Any = None,
) -> dict[str, Any]:
    """原生注册社区账号：校验游戏/表单/邮箱验证码 → WordPress wp_create_user → 自动登录。"""
    if not is_valid_device_id(device_id):
        raise HTTPException(400, "设备标识无效")
    _require_signing_ready()
    _require_account_game(db, game_id)
    username = (username or "").strip()
    email = (email or "").strip().lower()
    code = (code or "").strip()
    password = password or ""
    error = (
        validate_register_username(username)
        or validate_register_password(username, password)
        or validate_register_email(email)
        or validate_register_code(code)
    )
    if error:
        raise HTTPException(400, error)

    now = utcnow()
    code_row = _load_register_code(db, email, code, now)
    with _REGISTER_LOCK:
        try:
            if wp_auth.username_exists(username):
                raise HTTPException(400, "用户名已被注册")
            if wp_auth.email_exists(email):
                raise HTTPException(400, "该邮箱已注册，请登录")
        except wp_auth.WpLookupError as exc:
            log.warning("社区库不可用：%s", exc)
            raise HTTPException(503, ACCOUNT_UNAVAILABLE) from exc
        ip = client_ip(request) if request is not None else None
        created = wp_auth.create_wp_user(username, email, password, ip)
        if not created.get("ok"):
            reason = str(created.get("code") or "")
            if reason == "username_taken":
                raise HTTPException(400, "用户名已被注册")
            if reason == "email_taken":
                raise HTTPException(400, "该邮箱已注册，请登录")
            log.warning("WP 注册失败 code=%s", reason)
            raise HTTPException(503, created.get("message") or "注册服务暂不可用，请稍后重试")

    code_row.used_at = utcnow()
    db.commit()
    return login_account(db, username, password, game_id, device_id, request=request)


def unbind_card(
    db: Session, card_key: str, device_id: str, request: Any = None
) -> dict[str, Any]:
    """自助解绑（2026-10-31 一码多设备）：**只解绑本机**，同卡其它设备照常在线。

    2026-11-10 用户口径（原「非首次扣 3 天」整体下线）：**解绑不扣有效期、不限次数**。
    根因：一码多设备下有人反复解绑，把整张卡的有效期扣光 ⇒ 同卡其它设备也跟着不能用。
    现在解绑只解除本机绑定，卡的有效期与状态一律不动；管理员整卡强制解绑仍不走这里。
    """
    card = db.query(CardKey).filter(CardKey.key_code == card_key.strip()).first()
    if not card:
        raise HTTPException(404, "卡密不存在")
    bound_ids = [r.device_id for r in load_card_devices(db, card)]
    if not bound_ids:
        raise HTTPException(400, "卡密尚未绑定设备")
    if device_id not in bound_ids:
        raise HTTPException(403, "只能由当前绑定设备解绑")

    # 只删本机这一行；旧号从历史候选里也去掉，免得下次被当作漂移旧号复活
    db.query(CardDevice).filter(
        CardDevice.card_id == card.id, CardDevice.device_id == device_id
    ).delete(synchronize_session=False)
    _store_legacy_device_ids(
        card, [x for x in _load_legacy_device_ids(card) if x != device_id]
    )
    sync_primary_device(db, card)
    # 只吊销本机会话（多设备：同卡其它设备不掉线）
    db.query(SessionToken).filter(
        SessionToken.card_id == card.id,
        SessionToken.device_id == device_id,
        SessionToken.revoked.is_(False),
    ).update({"revoked": True})
    # 解绑是显式业务动作：解除本机卡关联（同时清 verified，统计不会再把它算「已验证」）
    db.query(OnlinePresence).filter(
        OnlinePresence.device_id == device_id, OnlinePresence.card_id == card.id
    ).update(
        {"card_id": None, "card_verified_at": None, "identity": "guest"},
        synchronize_session=False,
    )
    # 成功事件同样要带来源元数据（后台按设备追溯）；detail 只放内部标识，不放卡密
    record_auth_event(
        db,
        "unbind",
        device_id=device_id,
        card_id=card.id,
        detail=f"card#{card.id}",
        result="ok",
        identity="guest",  # 解绑后本机身份回到游客
        request=request,
    )
    db.commit()
    return {"message": "已解绑本机（不影响有效期）"}


def heartbeat(
    db: Session,
    token: str,
    game_id: str,
    device_id: str,
    legacy_device_ids: Optional[list[str]] = None,
    request: Any = None,
) -> dict[str, Any]:
    settings = get_settings()
    if not is_valid_device_id(device_id):
        raise HTTPException(400, "设备标识无效")
    _require_signing_ready()
    session = db.query(SessionToken).filter(SessionToken.token == token).first()
    if not session or session.revoked:
        # 账号会话被「单设备在线」顶掉时给明确原因（客户端据此提示「已在别处登录」）；
        # 仅当同一账号存在更新的有效会话时才判定被顶号，避免把过期/登出误报成顶号。
        if session is not None and int(session.wp_user_id or 0) > 0:
            # 只有「同账号还有别的**未过期且未撤销**会话」才算被顶号；
            # 单纯过期（没有新登录）不该报「已在其他设备登录」。
            other = (
                db.query(SessionToken.id)
                .filter(
                    SessionToken.wp_user_id == session.wp_user_id,
                    SessionToken.revoked.is_(False),
                    SessionToken.id != session.id,
                    SessionToken.expires_at > utcnow(),
                )
                .first()
            )
            if other is not None:
                raise HTTPException(401, ACCOUNT_KICKED)
        raise HTTPException(401, "会话无效，请重新登录")
    if session.game_id != game_id:
        raise HTTPException(401, "会话与设备/游戏不匹配")

    # 2026-10-04 云机修复：设备指纹漂移（云实例 SSAID 重算 / 重装换实例）会让同一个
    # 持卡人拿旧会话 + 新 device_id 打心跳，旧逻辑直接 401「会话与设备/游戏不匹配」，
    # 客户端把它当权威硬拒 → hardKickAuth → 菜单「未授权」。
    # 现在：仅当客户端自报的历史候选里含本会话原设备号（= 同一持有者的旧身份），
    # 或新 ID 已在卡密的已知历史列表里，才认定为合法迁移；否则维持原 401 语义。
    device_drift = False
    if session.device_id != device_id:
        requested = _normalize_legacy_device_ids(legacy_device_ids)
        if session.device_id not in requested:
            raise HTTPException(401, "会话与设备/游戏不匹配")
        device_drift = True

    now = utcnow()
    exp = session.expires_at
    if exp.tzinfo is None:
        from datetime import timezone

        exp = exp.replace(tzinfo=timezone.utc)
    if exp <= now:
        session.revoked = True
        db.commit()
        raise HTTPException(401, "会话已过期，请重新登录")

    # 2026-12-01：会话分两种 —— 卡密会话（card_id）与社区账号会话（wp_user_id）。
    # 账号会话没有卡密，直接走账号分支；两者都为空说明是脏数据，按无效会话处理。
    if session.card_id is None:
        if int(session.wp_user_id or 0) > 0:
            return _heartbeat_account(db, session, device_id, request=request)
        session.revoked = True
        db.commit()
        raise HTTPException(401, "会话无效，请重新登录")

    card = db.query(CardKey).filter(CardKey.id == session.card_id).first()
    if not card:
        session.revoked = True
        db.commit()
        raise HTTPException(401, "卡密不存在")
    try:
        ensure_card_usable(card, game_id)
    except HTTPException:
        # 封禁/过期/用尽：立刻吊销会话，避免客户端离线缓存继续放行
        session.revoked = True
        db.commit()
        raise
    # 一码多设备：本机号必须在卡内设备表里；不在时只有「会话原号仍在表内」的漂移可原位迁移
    dev_row = (
        db.query(CardDevice)
        .filter(CardDevice.card_id == card.id, CardDevice.device_id == device_id)
        .first()
    )
    if dev_row is None:
        old_row = None
        if device_drift:
            old_row = (
                db.query(CardDevice)
                .filter(
                    CardDevice.card_id == card.id,
                    CardDevice.device_id == session.device_id,
                )
                .first()
            )
        if old_row is None:
            session.revoked = True
            db.commit()
            raise HTTPException(403, "设备绑定已变更，请重新登录")
        # 原子迁移：漂移前的旧号原位换成新号（不占新名额），旧号进历史列表
        old_id = old_row.device_id
        old_row.device_id = device_id
        old_row.last_seen_at = now
        known = _load_legacy_device_ids(card)
        _store_legacy_device_ids(
            card, [old_id] + [x for x in known if x != device_id and x != old_id]
        )
        dev_row = old_row
    else:
        dev_row.last_seen_at = now
    sync_primary_device(db, card)
    if device_drift:
        session.device_id = device_id
        # 审计：设备漂移迁移必须留痕（与客户端 [auth] store verdict 日志一一对应）。
        # commit=False —— 由下面第 :441 行的统一 db.commit() 落库，避免中途提交半成品状态。
        record_auth_event(
            db,
            "heartbeat_device_drift",
            game_id=game_id,
            device_id=device_id,
            card_id=card.id,
            detail=f"session={getattr(session, 'id', None)} migrated",
            identity="card",
            request=request,
            commit=False,
        )

    session.last_seen_at = now
    session.expires_at = now + timedelta(minutes=settings.access_token_expire_minutes)
    _upsert_presence(db, game_id, device_id, card.id)
    # 先签票、后落库：签发失败整体回滚，不延长会话、不刷 presence
    boot = build_bootstrap(db, game_id, logged_in=True)
    # v2 非对称票（P1）：so 里只有公钥 ⇒ 破解者剥出来也签不出票
    grant2 = _issue_menu_grant(
        db,
        device_id=device_id,
        game_id=game_id,
        boot=boot,
        token=session.token,
        offline_cache_seconds=settings.offline_cache_seconds,
    )
    db.commit()
    db.refresh(card)
    return {
        "token": session.token,
        "expires_at": session.expires_at.isoformat(),
        "offline_cache_seconds": settings.offline_cache_seconds,
        "card": serialize_card_public(card, device_count=count_card_devices(db, card)),
        "bootstrap": boot,
        "grant2": grant2,
        "authorized": True,
    }


def _upsert_presence(
    db: Session,
    game_id: str,
    device_id: str,
    card_id: Optional[int] = None,
    *,
    update_card: bool = True,
) -> None:
    """刷新在线行（兼容旧调用名）。

    2026-11-15 起语义收紧：只有 update_card=True 且调用方确已认证时才写 card_id 与
    card_verified_at；update_card=False 只续 last_seen。非法 device_id 直接不写。
    """
    return touch_presence(
        db,
        game_id,
        device_id,
        card_id=card_id,
        verified=bool(update_card),
    )


def serialize_card_public(
    card: CardKey, device_count: Optional[int] = None
) -> dict[str, Any]:
    """卡密公开状态。device_count 传入实际绑定台数（0=允许不限台时前端显示用）。"""
    refresh_card_status(card)
    limit = device_limit(card)
    bound = (
        device_count if device_count is not None else (1 if card.device_id else 0)
    )
    remaining_uses = None
    if card.max_uses > 0:
        remaining_uses = max(card.max_uses - card.used_count, 0)
    return {
        "key_code": card.key_code,
        "scope": card.scope,
        "game_id": card.game_id,
        "duration_type": card.duration_type,
        "status": card.status,
        "expire_at": card.expire_at.isoformat() if card.expire_at else None,
        "activated_at": card.activated_at.isoformat() if card.activated_at else None,
        "max_uses": card.max_uses,
        "used_count": card.used_count,
        "remaining_uses": remaining_uses,
        "device_bound": bound > 0,
        "device_count": bound,
        "max_devices": limit,  # 0=不限台数
        "unbind_used": card.unbind_used,
        "can_unbind": bound > 0,  # 绑定的卡随时可自助解绑（只解本机）；2026-11-10 起解绑不再扣有效期
    }


def startup_toasts_for_game(db: Session, game_id: str) -> list[dict[str, Any]]:
    """后台「开屏 Toast」：enabled + 全局/该游戏 + startup_* 键，按 sort_order/id 排序。

    旧 /v1/bootstrap 的 startup_toasts 与 /v1/native-menu/startup-toasts 共用本函数，避免两套口径。
    """
    toasts = (
        db.query(ToastMessage)
        .filter(
            ToastMessage.enabled.is_(True),
            or_(
                and_(ToastMessage.scope == "global"),
                and_(ToastMessage.scope == "game", ToastMessage.game_id == game_id),
            ),
        )
        .order_by(ToastMessage.sort_order.asc(), ToastMessage.id.asc())
        .all()
    )
    # 仅 startup_* 进入开屏队列（忽略历史 login_success 等事件 Key）
    toasts = [t for t in toasts if (t.toast_key or "").startswith("startup")]
    return [{"id": t.id, "content": t.content, "type": t.toast_type or "info"} for t in toasts]


def build_bootstrap(db: Session, game_id: str, logged_in: bool = False) -> dict[str, Any]:
    now = utcnow()
    anns = (
        db.query(Announcement)
        .filter(
            Announcement.enabled.is_(True),
            or_(
                and_(Announcement.scope == "global"),
                and_(Announcement.scope == "game", Announcement.game_id == game_id),
            ),
        )
        .order_by(Announcement.sort_order.asc(), Announcement.id.desc())
        .all()
    )
    filtered = []
    for a in anns:
        vis = getattr(a, "visibility", None) or "always"
        if vis == "logged_in" and not logged_in:
            continue
        if vis == "logged_out" and logged_in:
            continue
        start = getattr(a, "start_at", None)
        end = getattr(a, "end_at", None)
        if start is not None:
            s = start if start.tzinfo else start.replace(tzinfo=__import__("datetime").timezone.utc)
            if now < s:
                continue
        if end is not None:
            e = end if end.tzinfo else end.replace(tzinfo=__import__("datetime").timezone.utc)
            if now > e:
                continue
        filtered.append(a)

    features = (
        db.query(FeatureFlag)
        .filter(FeatureFlag.game_id == game_id)
        .order_by(FeatureFlag.feat_num.asc())
        .all()
    )
    startup_toasts = startup_toasts_for_game(db, game_id)

    game = db.query(Game).filter(Game.game_id == game_id).first()
    # 2026-11-23（lead 定）：未在后台注册的 game_id 一律按「关卡密 + 功能不可用」下发。
    # 新包必须先到后台建游戏并连通，功能开关全部由后台下发；未注册不得放行。
    registered = game is not None
    menu_enabled = bool(game.enabled) if registered else False
    # 2026-12-01：登录模式以 games.auth_mode 为准（off/card/account）；
    # card_auth_enabled 降级为派生字段（== 'card'），老客户端仍读它。
    auth_mode = game_auth_mode(game) if registered else "off"
    card_auth_enabled = auth_mode == "card"

    return {
        "game_id": game_id,
        "announcements": [
            {
                "id": a.id,
                "scope": a.scope,
                "title": a.title,
                "content": a.content,
                "visibility": getattr(a, "visibility", None) or "always",
                "popup_mode": getattr(a, "popup_mode", None) or "every_open",
                "action_url": getattr(a, "action_url", None) or None,
                "action_label": getattr(a, "action_label", None) or None,
                "exit_enabled": bool(getattr(a, "exit_enabled", False)),
                "exit_label": getattr(a, "exit_label", None) or None,
                "close_label": getattr(a, "close_label", None) or None,
            }
            for a in filtered
        ],
        "features": [
            {
                "feat_num": f.feat_num,
                "name": f.name,
                "enabled": f.enabled,
            }
            for f in features
        ],
        "startup_toasts": startup_toasts,
        "toasts": {},  # 兼容旧字段；业务提示改由客户端固定文案
        "menu_enabled": menu_enabled,
        # 权威三态（2026-12-01）：off=免登录 / card=卡密 / account=社区账号
        "auth_mode": auth_mode,
        "card_auth_enabled": card_auth_enabled,
        "offline_cache_seconds": get_settings().offline_cache_seconds,
    }


def bootstrap_with_grant(
    db: Session,
    game_id: str,
    device_id: str | None = None,
    logged_in: bool = False,
    *,
    count_presence: bool = True,
    session_valid: bool = False,
    request: Any = None,
) -> dict[str, Any]:
    """公开 bootstrap；带 device_id 时刷新在线（打开菜单即计总在线）。

    卡密在线由登录/心跳写入 card_id；退出登录或关卡密时清掉 card_id（游客）。
    关卡密时额外下发 open 模式 v2 短票；签不出来就 503（fail closed），
    不再回退对称票。
    """
    boot = build_bootstrap(db, game_id, logged_in=logged_in)
    did = (device_id or "").strip()
    # 防御性双保险：bootstrap 是所有入口里最容易被脚本打的一个，即使上层漏校验，
    # 这里也不让非法串进在线表（touch_presence 内部同样有校验）。
    if did and not is_valid_device_id(did):
        did = ""
    if did:
        # 只有 off（免登录）才下发 open 票；account 模式不发 —— 必须先账号登录
        open_mode = boot.get("auth_mode") == "off"
        # 2026-11-23（lead 定）：未注册 game_id 不签票 —— 没有票客户端就锁死全部功能，
        # 这是「新包必须先到后台建游戏并连通才能用功能」的执行点。
        registered = (
            db.query(Game.id).filter(Game.game_id == game_id).first() is not None
        )
        # 2026-11-23 口径（lead 定，游客统计改造）：
        # - 需卡游戏的游客同样是真实用户（进游戏就会 bootstrap），**必须留痕**：
        #   未认证 bootstrap 只写 last_seen / guest_seen_at / identity=guest，
        #   **不写** card_id 与任何认证时间列 —— 认证事实只由 login / 带 token 心跳写入。
        # - 灌水防护改由「可疑上报直接丢弃」（routers/client.py + services/dropstats.py）
        #   与客户端协议证据承担，不再靠「干脆不记录」。
        # - 未注册 game_id 仍然什么都不写（否则后台没建的游戏会污染统计）。
        # 账号模式：只认登录/带 token 心跳写出的认证在线；未认证 bootstrap 不计在线
        # （2026-12-04 口径，被顶掉的旧设备不再以游客身份留在该游戏的在线里）。
        if registered and did and count_presence and boot.get("auth_mode") != "account":
            # 游客上线：首次出现，或离线 >=30 分钟后再出现（必须在 touch 之前判）
            due = (not session_valid) and guest_seen_due(db, game_id, did)
            touch_presence(db, game_id, did)  # 游客/观察值：不写 card_id / 认证时间
            if due:
                record_guest_seen(
                    db,
                    game_id=game_id,
                    device_id=did,
                    request=request,
                    commit=False,
                )
        if open_mode and registered:
            # 关卡密也不该是「无票自由发挥」：只发 v2 掩码票，签不出就 503
            # 先签票、后落库：签发失败整体回滚，不刷 presence
            boot["grant2"] = _issue_menu_grant(
                db,
                device_id=did,
                game_id=game_id,
                boot=boot,
                token=None,
                offline_cache_seconds=int(boot.get("offline_cache_seconds") or 180),
            )
        db.commit()
    return boot
