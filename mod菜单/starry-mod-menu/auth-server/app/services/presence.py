"""在线/活跃设备写入（2026-11-15 可信化）。

三条纪律：
1. 只接受形态合法的 device_id（见 app/deviceid.py）；非法串不落库、不进统计。
2. 只有**已认证**的调用（卡密 login / 带 token 的 heartbeat 成功）才能写 card_id 与
   card_verified_at；bootstrap 的 logged_in 是客户端自报布尔，不得当认证使用。
3. 任何地方都不许把 card_id 清成 NULL 来「表示游客」——那会让统计随最后一次请求漂移。
   需要解除关联时走 clear_card_presence()，由撤销/解绑等显式业务动作触发。
"""

from __future__ import annotations

from datetime import datetime, timedelta, timezone

from sqlalchemy import and_
from sqlalchemy.exc import IntegrityError
from sqlalchemy.orm import Session

from ..deviceid import is_valid_device_id
from ..models import OnlinePresence
from ..security import utcnow

# 同一设备 5 秒内的重复上报只更新一次，降低写放大（不影响在线判定，在线窗口是 90 秒）
WRITE_COALESCE_SECONDS = 5
# 游客「重新上线」判定：距上次上报 >= 30 分钟才算新的一次上线；
# 5 分钟心跳、进程重启后的立即重连都不会重复记「游客出现」。
GUEST_REAPPEAR_GAP_SECONDS = 1800.0


def _aware(value: datetime | None) -> datetime | None:
    if value is not None and value.tzinfo is None:
        return value.replace(tzinfo=timezone.utc)
    return value


def guest_seen_due(
    db: Session,
    game_id: str,
    device_id: str,
    gap_seconds: float = GUEST_REAPPEAR_GAP_SECONDS,
) -> bool:
    """是否该记一条「游客上线」：首次出现，或离线 >= gap 秒后重新出现。

    必须在 touch_presence() **之前**调用：touch_presence 会把 last_seen_at 更新为 now。
    """
    row = (
        db.query(OnlinePresence.last_seen_at)
        .filter(OnlinePresence.game_id == game_id, OnlinePresence.device_id == device_id)
        .first()
    )
    if row is None or row[0] is None:
        return True
    last = _aware(row[0])
    return (utcnow() - last).total_seconds() >= float(gap_seconds)


IDENTITY_CARD = "card"
IDENTITY_GUEST = "guest"
# 2026-12-01：社区账号会话（auth_mode=account）的在线身份
IDENTITY_ACCOUNT = "account"
# 「已认证」身份集合：游客上报不得把它们覆盖回 guest
IDENTITY_VERIFIED = (IDENTITY_CARD, IDENTITY_ACCOUNT)


def _apply_identity(
    row: OnlinePresence,
    now: datetime,
    card_id: int | None,
    verified: bool,
    wp_user_id: int | None = None,
) -> None:
    """统一维护身份快照（2026-11-23 游客统计）。

    - 认证上报（login / 带 token 的 heartbeat 成功）→ identity=card，并写
      card_id / card_verified_at / last_authenticated_at；
    - 未认证上报（bootstrap 游客上报）→ 只写 guest_seen_at；identity 仅在**当前不是 card**
      时才置 guest —— 登录过的设备不会因为一次游客上报被改回游客（否则统计会随最后一次
      请求漂移）。
    """
    row.last_seen_at = now
    if verified:
        row.card_id = card_id
        row.wp_user_id = wp_user_id
        row.card_verified_at = now
        row.identity = IDENTITY_ACCOUNT if wp_user_id else IDENTITY_CARD
        # 事实列只前进不倒退（并发请求携带的 now 可能先后颠倒）
        prev = _aware(row.last_authenticated_at)
        row.last_authenticated_at = now if prev is None or now > prev else prev
        return
    row.guest_seen_at = now
    if row.identity not in IDENTITY_VERIFIED:
        row.identity = IDENTITY_GUEST


def touch_presence(
    db: Session,
    game_id: str,
    device_id: str,
    *,
    card_id: int | None = None,
    verified: bool = False,
    wp_user_id: int | None = None,
) -> bool:
    """刷新在线行。verified=True 表示调用方已通过 token/卡密/账号认证。

    wp_user_id 只对账号会话（identity=account）有意义；卡密会话传 None。
    返回是否发生写入（未写=非法设备、或 5 秒内重复）。
    """
    if not is_valid_device_id(device_id):
        return False
    now = utcnow()
    row = (
        db.query(OnlinePresence)
        .filter(OnlinePresence.game_id == game_id, OnlinePresence.device_id == device_id)
        .first()
    )
    if row is not None:
        last = _aware(row.last_seen_at)
        if not verified and last is not None and (now - last) < timedelta(
            seconds=WRITE_COALESCE_SECONDS
        ):
            return False
        _apply_identity(row, now, card_id, verified, wp_user_id)
        return True

    try:
        with db.begin_nested():
            db.add(
                OnlinePresence(
                    game_id=game_id,
                    device_id=device_id,
                    card_id=card_id if verified else None,
                    card_verified_at=now if verified else None,
                    last_authenticated_at=now if verified else None,
                    last_seen_at=now,
                    created_at=now,  # 只有新行知道「首次观察时间」；历史行为 NULL=unknown
                    # 2026-11-23：身份快照与游客上报时间（游客行 card_id 恒为 NULL）
                    identity=(
                        (IDENTITY_ACCOUNT if wp_user_id else IDENTITY_CARD)
                        if verified
                        else IDENTITY_GUEST
                    ),
                    wp_user_id=wp_user_id if verified else None,
                    guest_seen_at=None if verified else now,
                )
            )
        return True
    except IntegrityError:
        # 并发插入：唯一键冲突说明另一请求已建行，改用更新路径（不抛 500、不丢 card 写入）
        row = (
            db.query(OnlinePresence)
            .filter(OnlinePresence.game_id == game_id, OnlinePresence.device_id == device_id)
            .first()
        )
        if row is None:
            return False
        _apply_identity(row, now, card_id, verified, wp_user_id)
        return True


def clear_card_presence(db: Session, card_id: int) -> int:
    """显式解除某张卡的设备关联（撤销/封禁/过期/解绑/迁移时调用）。

    只清 card_id 与 card_verified_at，保留在线行与 created_at：设备仍然在线，但不再算
    「卡密关联设备」。**last_authenticated_at 不清**：解绑后设备仍有过认证活动的事实，
    活跃≠持卡。调用方负责 commit。
    """
    return (
        db.query(OnlinePresence)
        .filter(OnlinePresence.card_id == card_id)
        .update(
            {"card_id": None, "card_verified_at": None, "identity": IDENTITY_GUEST},
            synchronize_session=False,
        )
    )


def clear_account_presence(
    db: Session,
    wp_user_id: int,
    *,
    keep_game_id: str | None = None,
    keep_device_id: str | None = None,
) -> int:
    """账号被新设备登录顶掉时，把旧设备的在线行降级为游客。

    只处理 ``identity=account`` 且 ``wp_user_id`` 匹配的行；保留 last_seen/created_at
    作为「设备在线过」的事实。调用方负责 commit。
    """
    q = db.query(OnlinePresence).filter(
        OnlinePresence.identity == IDENTITY_ACCOUNT,
        OnlinePresence.wp_user_id == int(wp_user_id),
    )
    if keep_game_id and keep_device_id:
        q = q.filter(
            ~and_(
                OnlinePresence.game_id == keep_game_id,
                OnlinePresence.device_id == keep_device_id,
            )
        )
    return q.update(
        {"wp_user_id": None, "identity": IDENTITY_GUEST},
        synchronize_session=False,
    )
