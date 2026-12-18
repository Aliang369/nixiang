"""菜单核心防御（Guard）路由：客户端握手 + 后台核心构建/风控管理。"""
from __future__ import annotations

import hmac

from fastapi import APIRouter, Depends, HTTPException, Request
from fastapi.security import HTTPAuthorizationCredentials, HTTPBearer
from sqlalchemy.orm import Session

from ..config import get_settings
from ..database import get_db
from ..deps import require_admin
from ..native_menu_schemas import (
    GuardBuildRegisterRequest,
    GuardChallengeRequest,
    GuardCoreStatusRequest,
    GuardSessionRequest,
    GuardSettingsRequest,
)
from ..security import decode_admin_token
from ..security_guard import client_ip
from ..services import guard_service
from ..services.events import record_admin_audit

router = APIRouter(prefix="/v1/guard", tags=["guard"])
admin_router = APIRouter(prefix="/v1/admin/native-menu", tags=["admin-guard"])
_bearer = HTTPBearer(auto_error=False)


def _require_build_or_admin(
    request: Request,
    creds: HTTPAuthorizationCredentials | None = Depends(_bearer),
) -> dict:
    token = (request.headers.get("x-guard-build-token") or "").strip()
    configured = (get_settings().guard_build_token or "").strip()
    if token and configured and hmac.compare_digest(token, configured):
        return {"sub": "build"}
    if creds:
        payload = decode_admin_token(creds.credentials)
        if payload:
            return payload
    raise HTTPException(401, "未授权")


@router.post("/challenge")
def guard_challenge(body: GuardChallengeRequest, request: Request, db: Session = Depends(get_db)):
    return {"ok": True, "data": guard_service.issue_challenge(
        db, body.core_build_id, body.device_id, body.install_id, body.client_nonce,
        host_cert_sha256=body.host_cert_sha256, ip=client_ip(request),
    )}


@router.post("/session")
def guard_session(body: GuardSessionRequest, request: Request, db: Session = Depends(get_db)):
    return {"ok": True, "data": guard_service.create_session(
        db, body.core_build_id, body.device_id, body.install_id,
        body.challenge, body.server_nonce, body.proof,
        host_cert_sha256=body.host_cert_sha256, ip=client_ip(request),
    )}


@admin_router.post("/guard-builds/register")
def guard_build_register(
    body: GuardBuildRegisterRequest,
    request: Request,
    payload: dict = Depends(_require_build_or_admin),
    db: Session = Depends(get_db),
):
    try:
        data = guard_service.register_core_build(
            db, body.model_dump(), registered_by=str(payload.get("sub") or ""),
            ip=client_ip(request),
        )
    except ValueError as exc:
        raise HTTPException(400, str(exc)) from exc
    record_admin_audit(
        db, str(payload.get("sub") or "build"), "guard.core_register",
        detail=f"CoreBuild={body.core_build_id[:64]} v{body.core_version[:32]}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "核心构建已登记", "data": data}


@admin_router.get("/guard-builds")
def guard_builds_list(_: dict = Depends(require_admin), db: Session = Depends(get_db)):
    return {"ok": True, "data": guard_service.list_core_builds(db)}


@admin_router.post("/guard-builds/{core_build_id}/status")
def guard_build_status(
    core_build_id: str,
    body: GuardCoreStatusRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    try:
        data = guard_service.set_core_status(
            db, core_build_id, body.status.strip().lower(),
            admin_name=str(payload.get("sub") or "admin"), ip=client_ip(request),
        )
    except ValueError as exc:
        raise HTTPException(400, str(exc)) from exc
    if data is None:
        raise HTTPException(404, "核心构建不存在")
    record_admin_audit(
        db, str(payload.get("sub") or "admin"), "guard.core_status",
        detail=f"CoreBuild={core_build_id[:64]} status={data['status']}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "核心构建已撤销" if data["status"] == "revoked" else "核心构建已恢复", "data": data}


@admin_router.get("/guard-settings")
def guard_settings_get(_: dict = Depends(require_admin), db: Session = Depends(get_db)):
    builds = guard_service.list_core_builds(db)
    events, _ = guard_service.list_guard_events(db, page=1, page_size=1)
    return {
        "ok": True,
        "data": {
            **guard_service.get_guard_settings(db),
            "core_count": len(builds),
            "active_core_count": sum(1 for b in builds if b["status"] == "active"),
        },
    }


@admin_router.post("/guard-settings")
def guard_settings_set(
    body: GuardSettingsRequest,
    request: Request,
    payload: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    try:
        data = guard_service.set_guard_settings(db, body.mode, body.min_core_version)
    except ValueError as exc:
        raise HTTPException(400, str(exc)) from exc
    record_admin_audit(
        db, str(payload.get("sub") or "admin"), "guard.settings",
        detail=f"mode={data['mode']} min_core={data['min_core_version']}",
        ip=client_ip(request), commit=True,
    )
    return {"ok": True, "message": "防御设置已保存", "data": data}


@admin_router.get("/guard-events")
def guard_events_list(
    event_type: str = "",
    core_build_id: str = "",
    device_id: str = "",
    page: int = 1,
    page_size: int = 30,
    _: dict = Depends(require_admin),
    db: Session = Depends(get_db),
):
    rows, total = guard_service.list_guard_events(
        db, event_type=event_type, core_build_id=core_build_id, device_id=device_id,
        page=page, page_size=page_size,
    )
    return {
        "ok": True,
        "data": rows,
        "meta": {"total": total, "page": max(page, 1), "page_size": min(max(page_size, 1), 100)},
    }
