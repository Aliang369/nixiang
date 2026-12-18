from __future__ import annotations

import json
import time
from datetime import datetime, timezone
from threading import Lock

from fastapi import APIRouter, Depends, HTTPException, Query, Request
from sqlalchemy import or_
from sqlalchemy.orm import Session

from ..database import get_db
from ..deps import require_admin
from ..config import get_settings
from ..native_menu_models import NativeMenuAnnouncement
from ..native_menu_schemas import (
    NativeMenuAccountAccessRequest,
    NativeMenuAnnouncementCreate,
    NativeMenuAnnouncementUpdate,
    NativeMenuDecisionRequest,
    NativeMenuGameAuthModeRequest,
    NativeMenuGameRequestUpdatesRequest,
    NativeMenuGameStatusRequest,
    NativeMenuGameUpdateRequest,
    NativeMenuPointsUnlockRequest,
    NativeMenuPolicyRequest,
    NativeMenuPresenceRequest,
    NativeMenuReportRequest,
    NativeMenuRuleRequest,
    TermsConfigRequest,
)
from ..security_guard import client_ip
from ..services import guard_service, native_menu_service as svc, terms_service, wp_auth, wp_points
from ..services.auth_service import startup_toasts_for_game
from ..services.events import record_admin_audit

async def _guard_dependency(request: Request, db: Session = Depends(get_db)):
    """所有 /v1/native-menu/* 请求经过 Guard 校验（off/log 模式可放行；enforce 模式缺签名拒绝）。"""
    raw = await request.body()
    return guard_service.verify_guard_request(request, raw, db)


router = APIRouter(prefix="/v1/native-menu", tags=["native-menu"], dependencies=[Depends(_guard_dependency)])
admin_router = APIRouter(prefix="/v1/admin/native-menu", tags=["admin-native-menu"])

# 公开上报的粗粒度 IP 限流（单进程内存，同 security_guard 的既有做派）。
# 只防刷；同一个清单指纹重复上报不会新增版本。
_RATE_LOCK = Lock()
_RATE_HITS: dict[str, list[float]] = {}
_RATE_WINDOW_SECONDS = 60.0
_RATE_MAX = 600


def _rate_hit(request: Request) -> None:
    key = client_ip(request) or "unknown"
    now = time.time()
    with _RATE_LOCK:
        hits = [t for t in _RATE_HITS.get(key, []) if now - t < _RATE_WINDOW_SECONDS]
        if len(hits) >= _RATE_MAX:
            raise HTTPException(429, "上报过于频繁，请稍后再试")
        hits.append(now)
        _RATE_HITS[key] = hits


def _admin_name(payload: dict) -> str:
    return str(payload.get("sub") or "unknown")


def _parse_filter_dt(value: str | None, *, end_of_day: bool = False):
    """设备日志（新）时间筛选：接受 ISO（含 Z），无时区按 UTC。"""
    if not value:
        return None
    raw = value.strip()
    if not raw:
        return None
    if raw.endswith("Z"):
        raw = raw[:-1] + "+00:00"
    try:
        dt = datetime.fromisoformat(raw)
    except ValueError as exc:
        raise HTTPException(400, f"时间格式无效: {value}") from exc
    if dt.tzinfo is None:
        dt = dt.replace(tzinfo=timezone.utc)
    if end_of_day and len(value) <= 10:
        dt = dt.replace(hour=23, minute=59, second=59, microsecond=999999)
    return dt


@router.get("/terms")
def native_menu_terms(db: Session = Depends(get_db)):
    """客户端「使用条款」弹窗内容（后台设置可配置；未配置时返回默认文案）。"""
    return {"ok": True, "data": terms_service.get_terms(db)}


@router.post("/report")
def native_menu_report(
    body: NativeMenuReportRequest, request: Request, db: Session = Depends(get_db)
):
    """客户端上报当前菜单清单；按内容指纹去重，未审核只进待审队列。"""
    _rate_hit(request)
    try:
        size = len(json.dumps(body.manifest, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))
    except (TypeError, ValueError):
        raise HTTPException(400, "manifest 无法序列化为 JSON")
    if size > svc.MAX_MANIFEST_BYTES:
        raise HTTPException(413, "manifest 过大")
    manifest_game = body.manifest.get("gameId") if isinstance(body.manifest, dict) else None
    if body.game_id and str(manifest_game or "").strip() != body.game_id.strip():
        raise HTTPException(400, "game_id 与 manifest.gameId 不一致")
    try:
        data = svc.submit_report(
            db, body.manifest, body.device_id,
            body.app_version_name or "", int(body.app_version_code or 0),
        )
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    return {"ok": True, "message": "ok", "data": data}


@router.get("/entitlement")
def native_menu_entitlement(
    game_id: str = Query(min_length=1, max_length=64),
    fingerprint: str = Query(min_length=1, max_length=64),
    db: Session = Depends(get_db),
):
    """客户端按自己上报的清单指纹取放行结果；未批准/已停用一律空列表。"""
    return {"ok": True, "message": "ok", "data": svc.entitlement(db, game_id, fingerprint)}


@router.post("/account-access")
def native_menu_account_access(
    body: NativeMenuAccountAccessRequest, db: Session = Depends(get_db)
):
    """登录账号的功能解锁状态：VIP 等级、定制命中、积分已解锁 + 实时积分。"""
    try:
        data = svc.account_access(db, body.game_id, body.fingerprint, body.device_id, body.token)
    except svc.NativeMenuAuthError as exc:
        raise HTTPException(401, str(exc)) from exc
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    except wp_auth.WpLookupError as exc:
        raise HTTPException(503, "社区库暂不可用，请稍后重试") from exc
    return {"ok": True, "message": "ok", "data": data}


@router.post("/points-unlock")
def native_menu_points_unlock(
    body: NativeMenuPointsUnlockRequest, db: Session = Depends(get_db)
):
    """积分解锁：服务端扣社区积分 + 本地日志 + 24 小时/永久解锁记录。"""
    try:
        data = svc.points_unlock(
            db, body.game_id, body.fingerprint, body.device_id, body.token, body.feature_key
        )
    except svc.NativeMenuAuthError as exc:
        raise HTTPException(401, str(exc)) from exc
    except wp_points.InsufficientPoints as exc:
        raise HTTPException(400, f"积分不足（当前 {exc.balance} 积分）") from exc
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    except wp_auth.WpLookupError as exc:
        raise HTTPException(503, "社区积分服务暂不可用，请稍后重试") from exc
    return {"ok": True, "message": "解锁成功", "data": data}


@router.get("/startup-toasts")
def native_menu_startup_toasts(
    game_id: str = Query(min_length=1, max_length=64),
    db: Session = Depends(get_db),
):
    """新 mod 菜单开屏 Toast：与旧 /v1/bootstrap 的 startup_toasts 同源同口径。"""
    return {"ok": True, "data": {"game_id": game_id, "startup_toasts": startup_toasts_for_game(db, game_id)}}


@router.get("/announcements")
def native_menu_announcements(
    game_id: str = Query(min_length=1, max_length=64),
    db: Session = Depends(get_db),
):
    """新 mod 菜单远程公告：服务端按当前时刻筛出当前游戏生效公告，按 sort_order 升序下发。"""
    return {
        "ok": True,
        "data": {
            "game_id": game_id,
            "server_time": int(time.time()),
            "announcements": svc.active_native_announcements(db, game_id),
        },
    }


@router.post("/presence")
def native_menu_presence(
    body: NativeMenuPresenceRequest, request: Request, db: Session = Depends(get_db)
):
    """新 mod 菜单在线/活跃上报：只分游客与账号，不写旧 online_presence、无卡密态。"""
    try:
        data = svc.record_presence(
            db, body.game_id, body.device_id, body.token,
            body.app_version_name or "", int(body.app_version_code or 0),
            body.manifest_fingerprint or "",
        )
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    return {"ok": True, "message": "ok", "data": data}


@admin_router.get("/overview")
def native_menu_admin_overview(_: dict = Depends(require_admin), db: Session = Depends(get_db)):
    return {"ok": True, "data": svc.overview(db)}


@admin_router.get("/terms")
def native_menu_admin_terms_get(
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """后台设置：读取当前使用条款配置与默认值（供「恢复默认」）。"""
    return {"ok": True, "data": terms_service.get_terms(db), "defaults": terms_service.default_terms()}


@admin_router.post("/terms")
def native_menu_admin_terms_save(
    body: TermsConfigRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """后台设置：保存使用条款文案与联系邮箱（客户端下次刷新自动获取）。"""
    try:
        data = terms_service.update_terms(
            db, body.title, body.subtitle, body.highlight, body.lines, body.email)
    except terms_service.TermsValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    title = data.get("title", "")
    record_admin_audit(
        db, _admin_name(payload), "terms.update",
        detail=f"使用条款配置已更新 标题={title[:40]} 正文={len(data.get('lines') or [])}行",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "使用条款配置已保存", "data": data}


@admin_router.get("/point-logs")
def native_menu_admin_point_logs(
    q: str = "",
    game_id: str = "",
    page: int = 1,
    page_size: int = 20,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """积分消耗：积分解锁功能的扣减日志（本地日志，与社区真实积分扣减一一对应）。"""
    rows, total = svc.list_point_logs(db, q=q, game_id=game_id, page=page, page_size=page_size)
    return {
        "ok": True,
        "data": rows,
        "meta": {"total": total, "page": max(page, 1), "page_size": min(max(page_size, 1), 100)},
    }


@admin_router.get("/dashboard")
def native_menu_admin_dashboard(_: dict = Depends(require_admin), db: Session = Depends(get_db)):
    """新 mod 菜单数据看板（游客/账号，独立于旧数据看板）。"""
    return {"ok": True, "data": svc.native_menu_dashboard(db)}



@admin_router.get("/devices")
def native_menu_admin_devices(
    device_id: str | None = None,
    account: str | None = None,
    game_id: str | None = None,
    identity: str | None = None,
    from_at: str | None = None,
    to_at: str | None = None,
    page: int = 1,
    page_size: int = 20,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """设备日志（新）列表：native_menu_presence 快照，按 game_id+device_id 去重。

    account 传社区邮箱或用户名（精确匹配）；社区库不可用返回 503（不伪装成空）。
    """
    wp_user_id = None
    account_q = (account or "").strip()
    window = int(get_settings().online_window_seconds or 90)
    if account_q:
        try:
            user = wp_auth.find_wp_user(account_q)
        except wp_auth.WpLookupError as exc:
            raise HTTPException(503, "社区库不可用，无法按账号筛选") from exc
        if user is None:
            return {"ok": True, "data": [], "meta": {"total": 0, "page": max(page, 1), "page_size": min(max(page_size, 1), 200)}, "online_window_seconds": window}
        wp_user_id = int(user["id"])
    rows, total = svc.list_device_log(
        db, device_id=device_id, game_id=game_id, identity=identity, wp_user_id=wp_user_id,
        from_dt=_parse_filter_dt(from_at), to_dt=_parse_filter_dt(to_at, end_of_day=True),
        page=page, page_size=page_size,
    )
    return {
        "ok": True,
        "data": rows,
        "meta": {"total": total, "page": max(page, 1), "page_size": min(max(page_size, 1), 200)},
        "online_window_seconds": window,
    }


@admin_router.get("/devices/{device_id}")
def native_menu_admin_device_detail(
    device_id: str,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    data = svc.device_log_detail(db, device_id)
    if data is None:
        raise HTTPException(404, "设备不存在")
    return {"ok": True, "data": data}


@admin_router.get("/games")
def native_menu_admin_games(
    q: str = "",
    state: str = "published",
    page: int = 1,
    page_size: int = 20,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    rows, total = svc.list_games(db, q=q, state=state, page=page, page_size=page_size)
    return {
        "ok": True,
        "data": rows,
        "meta": {"total": total, "page": max(page, 1), "page_size": min(max(page_size, 1), 100)},
    }


@admin_router.post("/games/{game_id}/status")
def native_menu_admin_game_status(
    game_id: str,
    body: NativeMenuGameStatusRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """整款游戏的「游戏状态」总开关：停止后全部版本、全部功能不可用。"""
    data = svc.set_game_enabled(db, game_id, body.enabled)
    if data is None:
        raise HTTPException(404, "游戏不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.game_status",
        detail=f"游戏={game_id} 游戏状态={'开启' if body.enabled else '停止'}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "已开启游戏" if body.enabled else "已停止游戏", "data": data}


@admin_router.post("/games/{game_id}/auth-mode")
def native_menu_admin_game_auth_mode(
    game_id: str,
    body: NativeMenuGameAuthModeRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """「登录模式」：off=免登录（仍可自愿登录社区账号），account=账号登录（客户端未登录账号时全部功能禁止，按钮显示登录解锁）。"""
    try:
        data = svc.set_game_auth_mode(db, game_id, body.auth_mode)
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "游戏不存在")
    mode = data["auth_mode"]
    mode_label = "账号登录" if mode == svc.AUTH_MODE_ACCOUNT else "免登录"
    record_admin_audit(
        db, _admin_name(payload), "native_menu.game_auth_mode",
        detail=f"游戏={game_id} 登录模式={mode_label}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "已设为" + mode_label, "data": data}


@admin_router.get("/games/{game_id}")
def native_menu_admin_game_detail(
    game_id: str,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """游戏详情（编辑游戏弹窗三 Tab 数据）。"""
    data = svc.get_game_detail(db, game_id)
    if data is None:
        raise HTTPException(404, "游戏不存在")
    return {"ok": True, "data": data}


@admin_router.patch("/games/{game_id}")
def native_menu_admin_game_update(
    game_id: str,
    body: NativeMenuGameUpdateRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """保存编辑游戏：基础信息 / 下载渠道 / 游戏渠道 / 请求更新开关。"""
    try:
        data = svc.update_game(db, game_id, body.model_dump(exclude_unset=True))
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "游戏不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.game_update",
        detail=f"游戏={game_id} 名称={data.get('name','')[:32]} 渠道数={len(data.get('channels') or [])}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "游戏已保存", "data": data}


@admin_router.post("/games/{game_id}/request-updates")
def native_menu_admin_game_request_updates(
    game_id: str,
    body: NativeMenuGameRequestUpdatesRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """「请求更新」接收开关（先做后台接口，后续再与社区对接）。"""
    data = svc.set_game_request_updates(db, game_id, body.enabled)
    if data is None:
        raise HTTPException(404, "游戏不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.game_request_updates",
        detail=f"游戏={game_id} 请求更新={'开启' if body.enabled else '停用'}",
        ip=client_ip(request), commit=True,
    )
    return {
        "ok": True,
        "message": "已开启请求更新" if body.enabled else "已停用请求更新",
        "data": data,
    }


@admin_router.get("/vip-levels")
def native_menu_admin_vip_levels(_: dict = Depends(require_admin)):
    """社区后台当前配置的会员等级（Zibll pay_user_vip_*），供解锁方式下拉选择。"""
    try:
        levels = wp_auth.list_vip_levels()
    except wp_auth.WpLookupError as exc:
        raise HTTPException(503, "社区库暂不可用，无法读取会员等级") from exc
    return {"ok": True, "data": {"levels": levels}}


@admin_router.post("/versions/{version_id}/rules")
def native_menu_admin_set_rules(
    version_id: int,
    body: NativeMenuRuleRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    """配置功能解锁方式（单选）：free / vip / custom / points；支持单功能与整版本批量。"""
    try:
        data = svc.set_feature_rules(
            db, version_id, body.keys, body.unlock_type,
            vip_level=body.vip_level, points_cost=body.points_cost,
            points_mode=body.points_mode, custom_emails=body.custom_emails,
        )
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    except wp_auth.WpLookupError as exc:
        raise HTTPException(503, "社区库暂不可用，请稍后重试") from exc
    if data is None:
        raise HTTPException(404, "原生菜单版本不存在")
    kind_label = {"free": "免费", "vip": "会员专属", "custom": "定制专属", "points": "积分解锁"}.get(
        (body.unlock_type or "").strip().lower(), body.unlock_type
    )
    record_admin_audit(
        db, _admin_name(payload), "native_menu.feature_rules",
        detail=f"版本=#{version_id} 功能={len(body.keys)}项 解锁方式={kind_label}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": f"已设置 {len(body.keys)} 项功能为{kind_label}", "data": data}


@admin_router.get("/pending")
def native_menu_admin_pending(
    limit: int = 100,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    return {"ok": True, "data": svc.list_pending(db, limit=limit)}


@admin_router.get("/games/{game_id}/versions")
def native_menu_admin_versions(
    game_id: str,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    return {"ok": True, "data": svc.list_versions(db, game_id)}


@admin_router.get("/versions/{version_id}")
def native_menu_admin_version_detail(
    version_id: int,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    data = svc.get_version_detail(db, version_id)
    if data is None:
        raise HTTPException(404, "原生菜单版本不存在")
    return {"ok": True, "data": data}


@admin_router.post("/versions/{version_id}/policies")
def native_menu_admin_set_policies(
    version_id: int,
    body: NativeMenuPolicyRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    try:
        data = svc.set_policies(db, version_id, body.allowed)
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "原生菜单版本不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.policies",
        detail=f"版本={version_id} 放行 {len(body.allowed)} 项",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "放行开关已保存", "data": data}


@admin_router.post("/versions/{version_id}/approve")
def native_menu_admin_approve(
    version_id: int,
    body: NativeMenuDecisionRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    try:
        data = svc.approve_version(db, version_id, body.allowed, body.note, _admin_name(payload))
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "原生菜单版本不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.approve",
        detail=f"游戏={data['game_id']} 版本={version_id} 指纹={data['fingerprint'][:16]} 功能={data['feature_count']}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "已通过并发布", "data": data}


@admin_router.post("/versions/{version_id}/reject")
def native_menu_admin_reject(
    version_id: int,
    body: NativeMenuDecisionRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    try:
        data = svc.reject_version(db, version_id, body.note, _admin_name(payload))
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "原生菜单版本不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.reject",
        detail=f"游戏={data['game_id']} 版本={version_id} 备注={body.note or '—'}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "已拒绝", "data": data}


@admin_router.post("/versions/{version_id}/retire")
def native_menu_admin_retire(
    version_id: int,
    body: NativeMenuDecisionRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    try:
        data = svc.retire_version(db, version_id, body.note, _admin_name(payload))
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "原生菜单版本不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.retire",
        detail=f"游戏={data['game_id']} 版本={version_id} 备注={body.note or '—'}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "该版本已停用", "data": data}


@admin_router.post("/versions/{version_id}/restore")
def native_menu_admin_restore(
    version_id: int,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    try:
        data = svc.restore_version(db, version_id, _admin_name(payload))
    except svc.NativeMenuValidationError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "原生菜单版本不存在")
    record_admin_audit(
        db, _admin_name(payload), "native_menu.restore",
        detail=f"游戏={data['game_id']} 版本={version_id}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "已恢复启用", "data": data}


# ----- 远程公告（新）：新 mod 菜单专属 CRUD -----
def _ann_utc(value):
    if value is None:
        return None
    return value if value.tzinfo is not None else value.replace(tzinfo=timezone.utc)


@admin_router.get("/announcements")
def native_menu_admin_announcements(
    q: str = "",
    game_id: str = "",
    scope: str = "",
    enabled: bool | None = None,
    page: int = 1,
    page_size: int = 50,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    page = max(1, int(page or 1))
    page_size = min(max(int(page_size or 50), 1), 100)
    query = db.query(NativeMenuAnnouncement)
    qq = (q or "").strip()
    if qq:
        like = f"%{qq}%"
        query = query.filter(or_(
            NativeMenuAnnouncement.title.ilike(like),
            NativeMenuAnnouncement.content.ilike(like),
        ))
    if scope:
        query = query.filter(NativeMenuAnnouncement.scope == scope)
    if enabled is not None:
        query = query.filter(NativeMenuAnnouncement.enabled.is_(enabled))
    if game_id:
        query = query.filter(or_(
            NativeMenuAnnouncement.scope == "global",
            NativeMenuAnnouncement.game_id == game_id,
        ))
    total = query.count()
    rows = (
        query.order_by(NativeMenuAnnouncement.sort_order.asc(), NativeMenuAnnouncement.id.asc())
        .offset((page - 1) * page_size)
        .limit(page_size)
        .all()
    )
    return {
        "ok": True,
        "data": [svc.native_announcement_dict(a) for a in rows],
        "meta": {"total": total, "page": page, "page_size": page_size},
        "server_time": int(time.time()),
    }


@admin_router.post("/announcements")
def native_menu_admin_announcement_create(
    body: NativeMenuAnnouncementCreate,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    title = (body.title or "").strip()
    content = (body.content or "").strip()
    if not title:
        raise HTTPException(400, "标题不能为空")
    if not content:
        raise HTTPException(400, "内容不能为空")
    scope = body.scope or "global"
    game_id = (body.game_id or "").strip() or None
    if scope == "game" and not game_id:
        raise HTTPException(400, "单游戏公告必须指定 game_id")
    if scope == "global":
        game_id = None
    start_at = _ann_utc(body.start_at)
    end_at = _ann_utc(body.end_at)
    if start_at is not None and end_at is not None and end_at < start_at:
        raise HTTPException(400, "结束时间不能早于开始时间")
    a = NativeMenuAnnouncement(
        scope=scope,
        game_id=game_id,
        title=title,
        content=content,
        enabled=bool(body.enabled),
        sort_order=int(body.sort_order or 0),
        popup_mode=body.popup_mode or "every_open",
        start_at=start_at,
        end_at=end_at,
        countdown_seconds=int(body.countdown_seconds or 0),
    )
    db.add(a)
    db.flush()
    record_admin_audit(
        db, _admin_name(payload), "native_announcements.create",
        detail=f"ID={a.id} 标题={a.title}",
        ip=client_ip(request), commit=False,
    )
    db.commit()
    db.refresh(a)
    return {"ok": True, "message": "公告已创建", "data": svc.native_announcement_dict(a)}


@admin_router.patch("/announcements/{ann_id}")
def native_menu_admin_announcement_update(
    ann_id: int,
    body: NativeMenuAnnouncementUpdate,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    a = db.query(NativeMenuAnnouncement).filter(NativeMenuAnnouncement.id == ann_id).first()
    if not a:
        raise HTTPException(404, "公告不存在")
    data = body.model_dump(exclude_unset=True)
    for key in ("scope", "title", "content", "enabled", "sort_order", "popup_mode", "countdown_seconds"):
        if key in data and data[key] is None:
            raise HTTPException(400, "字段不能为空")
    if "title" in data:
        data["title"] = data["title"].strip()
        if not data["title"]:
            raise HTTPException(400, "标题不能为空")
    if "content" in data:
        data["content"] = data["content"].strip()
        if not data["content"]:
            raise HTTPException(400, "内容不能为空")
    scope = data.get("scope", a.scope)
    if "game_id" in data:
        game_id = (data.get("game_id") or "").strip() or None
    else:
        game_id = a.game_id
    if scope == "game" and not game_id:
        raise HTTPException(400, "单游戏公告必须指定 game_id")
    if scope == "global":
        game_id = None
    start_at = _ann_utc(data["start_at"]) if "start_at" in data else _ann_utc(a.start_at)
    end_at = _ann_utc(data["end_at"]) if "end_at" in data else _ann_utc(a.end_at)
    if start_at is not None and end_at is not None and end_at < start_at:
        raise HTTPException(400, "结束时间不能早于开始时间")
    for key, value in data.items():
        setattr(a, key, value)
    a.scope = scope
    a.game_id = game_id
    a.start_at = start_at
    a.end_at = end_at
    record_admin_audit(
        db, _admin_name(payload), "native_announcements.update",
        detail=f"ID={ann_id}",
        ip=client_ip(request), commit=False,
    )
    db.commit()
    db.refresh(a)
    return {"ok": True, "message": "公告已更新", "data": svc.native_announcement_dict(a)}


@admin_router.delete("/announcements/{ann_id}")
def native_menu_admin_announcement_delete(
    ann_id: int,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    a = db.query(NativeMenuAnnouncement).filter(NativeMenuAnnouncement.id == ann_id).first()
    if not a:
        raise HTTPException(404, "公告不存在")
    title = a.title
    db.delete(a)
    record_admin_audit(
        db, _admin_name(payload), "native_announcements.delete",
        detail=f"ID={ann_id} 标题={title}",
        ip=client_ip(request), commit=False,
    )
    db.commit()
    return {"ok": True, "message": "公告已删除"}
