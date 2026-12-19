"""菜单核心防御（Guard）：核心构建登记、challenge/会话握手、请求签名校验、响应加密、风控事件。"""
from __future__ import annotations

import base64
import hashlib
import hmac
import json
import os
import secrets
import threading
import time
from datetime import timedelta, timezone

from fastapi import HTTPException
from sqlalchemy.orm import Session

from ..config import get_settings
from ..models import SiteSetting
from ..native_menu_models import (
    GuardChallenge,
    GuardEvent,
    GuardSession,
    MenuCoreBuild,
)
from ..security import utcnow

GUARD_MODES = ("off", "log", "enforce")
KEY_MODE = "guard.mode"
KEY_MIN_CORE = "guard.min_core_version"
HEADER_CORE_ID = "x-core-id"
HEADER_CORE_BUILD = "x-core-build"
HEADER_DEVICE_ID = "x-device-id"
HEADER_SESSION = "x-guard-session"
HEADER_TIMESTAMP = "x-timestamp"
HEADER_NONCE = "x-nonce"
HEADER_SIGNATURE = "x-signature"

_nonce_lock = threading.Lock()
_seen_nonces: dict[str, float] = {}


def _utc(value):
    return value if value.tzinfo is not None else value.replace(tzinfo=timezone.utc)


def _iso(value):
    return _utc(value).isoformat() if value is not None else None


def canonical_manifest(manifest: dict) -> bytes:
    clean = {k: v for k, v in (manifest or {}).items() if k != "signature"}
    return json.dumps(clean, ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode("utf-8")


def _load_core_public_key():
    raw = (get_settings().guard_core_public_key or "").strip()
    if not raw:
        return None
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
        from cryptography.hazmat.primitives import serialization
        if os.path.isfile(raw):
            data = open(raw, "rb").read()
            if b"BEGIN PUBLIC KEY" in data:
                return serialization.load_pem_public_key(data)
            raw = data.decode("utf-8").strip()
        if len(raw) == 64:
            return Ed25519PublicKey.from_public_bytes(bytes.fromhex(raw))
        if b"BEGIN PUBLIC KEY" in raw.encode("utf-8"):
            return serialization.load_pem_public_key(raw.encode("utf-8"))
    except Exception:
        return None
    return None


def _hmac_hex(key_hex: str, message: str) -> str:
    return hmac.new(bytes.fromhex(key_hex), message.encode("utf-8"), hashlib.sha256).hexdigest()


def derive_session_key(verify_key_hex: str, core_build_id: str, device_id: str,
                       install_id: str, challenge: str, server_nonce: str, host_cert: str = "") -> str:
    msg = "guard-session-v1|" + "|".join([core_build_id, device_id, install_id, challenge, server_nonce, host_cert])
    return _hmac_hex(verify_key_hex, msg)


def expected_proof(verify_key_hex: str, core_build_id: str, device_id: str,
                   install_id: str, challenge: str, server_nonce: str, host_cert: str = "") -> str:
    msg = "guard-proof-v1|" + "|".join([core_build_id, device_id, install_id, challenge, server_nonce, host_cert])
    return _hmac_hex(verify_key_hex, msg)


def core_host_certs(core: MenuCoreBuild) -> set[str]:
    """核心清单里允许的宿主签名证书 SHA-256 列表（悬浮球宿主/游戏适配包可多个）。"""
    try:
        manifest = json.loads(core.manifest_json or "{}")
    except Exception:
        return set()
    raw = manifest.get("host_certs") or []
    if not isinstance(raw, list):
        return set()
    return {str(x).strip().lower() for x in raw if isinstance(x, str) and len(x.strip()) == 64}


def _normalize_cert(value: str) -> str:
    return (value or "").strip().lower()


def _version_tuple(value: str) -> tuple:
    parts = []
    for chunk in str(value or "").strip().split("."):
        num = ""
        for ch in chunk:
            if ch.isdigit():
                num += ch
            else:
                break
        parts.append(int(num) if num else 0)
    while len(parts) < 3:
        parts.append(0)
    return tuple(parts)


def _assert_core_min_version(core: MenuCoreBuild, db: Session, device_id: str, ip: str) -> None:
    min_version = get_guard_settings(db).get("min_core_version") or ""
    if min_version and _version_tuple(core.core_version) < _version_tuple(min_version):
        record_event(db, "guard_blocked", reason="core_version_too_low",
                     core_build_id=core.core_build_id, device_id=device_id[:128], ip=ip,
                     detail="min=" + min_version)
        raise HTTPException(403, "core_version_too_low")


def _assert_host_cert(core: MenuCoreBuild, host_cert: str, db: Session, device_id: str, ip: str) -> str:
    cert = _normalize_cert(host_cert)
    allowed = core_host_certs(core)
    if not cert or cert not in allowed:
        record_event(db, "guard_blocked", reason="host_cert_mismatch", core_build_id=core.core_build_id,
                     device_id=device_id[:128], ip=ip)
        raise HTTPException(403, "host_cert_mismatch")
    return cert


def _setting_row(db: Session, key: str) -> SiteSetting | None:
    return db.query(SiteSetting).filter(SiteSetting.key == key).first()


def get_guard_settings(db: Session) -> dict:
    mode_row = _setting_row(db, KEY_MODE)
    min_row = _setting_row(db, KEY_MIN_CORE)
    mode = (mode_row.value if mode_row else "").strip().lower()
    if mode not in GUARD_MODES:
        mode = (get_settings().guard_default_mode or "log").strip().lower()
        if mode not in GUARD_MODES:
            mode = "log"
    return {
        "mode": mode,
        "min_core_version": (min_row.value if min_row else "").strip(),
    }


def set_guard_settings(db: Session, mode: str | None = None, min_core_version: str | None = None) -> dict:
    if mode is not None:
        mode = str(mode).strip().lower()
        if mode not in GUARD_MODES:
            raise ValueError("防御模式只能是：关闭、观察记录或强制拦截")
        row = _setting_row(db, KEY_MODE)
        if row is None:
            db.add(SiteSetting(key=KEY_MODE, value=mode))
        else:
            row.value = mode
    if min_core_version is not None:
        value = str(min_core_version).strip()[:64]
        row = _setting_row(db, KEY_MIN_CORE)
        if row is None:
            db.add(SiteSetting(key=KEY_MIN_CORE, value=value))
        else:
            row.value = value
    db.commit()
    return get_guard_settings(db)


def record_event(db: Session, event_type: str, reason: str = "", detail: str = "",
                 core_build_id: str = "", device_id: str = "", game_id: str = "", ip: str = "",
                 commit: bool = True) -> None:
    try:
        db.add(GuardEvent(
            event_type=(event_type or "")[:64],
            reason=(reason or "")[:128],
            detail=(detail or "")[:512],
            core_build_id=(core_build_id or "")[:128],
            device_id=(device_id or "")[:128],
            game_id=(game_id or "")[:64],
            ip=(ip or "")[:64],
        ))
        if commit:
            db.commit()
    except Exception:
        try:
            db.rollback()
        except Exception:
            pass


def _validate_schema2_manifest(manifest: dict) -> None:
    if manifest.get("schema") != 2:
        return
    def _hex64(value) -> bool:
        s = str(value or "").strip().lower()
        return len(s) == 64 and all(c in "0123456789abcdef" for c in s)
    for key in ("template_hash", "guard_hash"):
        if not _hex64(manifest.get(key)):
            raise ValueError("schema 2 清单缺少合法的 %s" % key)
    if "hook_hash" in manifest and not _hex64(manifest.get("hook_hash")):
        raise ValueError("schema 2 清单 hook_hash 必须是 64 位 hex")
    artifacts = manifest.get("artifacts")
    if not isinstance(artifacts, dict) or not artifacts:
        raise ValueError("schema 2 清单缺少 artifacts")
    mapping = {"menu.apk": "template_hash", "hook": "hook_hash", "guard.so": "guard_hash"}
    for key, art in artifacts.items():
        if not isinstance(art, dict):
            raise ValueError("artifacts.%s 必须是对象" % key)
        size = art.get("size")
        sha = str(art.get("sha256") or "").strip().lower()
        if not isinstance(size, int) or isinstance(size, bool) or size <= 0:
            raise ValueError("artifacts.%s.size 必须为正整数" % key)
        if not _hex64(sha):
            raise ValueError("artifacts.%s.sha256 必须是 64 位 hex" % key)
        field = mapping.get(str(key))
        if field and manifest.get(field) != sha:
            raise ValueError("artifacts.%s.sha256 与 %s 不一致" % (key, field))
    if "hook_hash" in manifest and "hook" not in artifacts:
        raise ValueError("schema 2 清单缺 artifacts.hook")
    games = manifest.get("games")
    if not isinstance(games, list) or not games:
        raise ValueError("schema 2 清单缺少 games")


def verify_core_manifest(manifest: dict, signature_hex: str) -> bool:
    pub = _load_core_public_key()
    if pub is None:
        return False
    try:
        sig = bytes.fromhex((signature_hex or "").strip())
        if len(sig) != 64:
            return False
        pub.verify(sig, canonical_manifest(manifest))
        return True
    except Exception:
        return False


def register_core_build(db: Session, payload: dict, registered_by: str = "", ip: str = "") -> dict:
    core_build_id = str(payload.get("core_build_id") or "").strip()[:128]
    core_version = str(payload.get("core_version") or "").strip()[:64]
    signature = str(payload.get("signature") or "").strip()
    core_hash = str(payload.get("core_hash") or "").strip()[:128]
    verify_key = str(payload.get("verify_key") or "").strip().lower()
    watermark = str(payload.get("watermark") or "").strip()[:128]
    games = payload.get("games") or []
    manifest = payload.get("manifest")
    if not core_build_id or not core_version:
        raise ValueError("缺少 core_build_id 或 core_version")
    if not isinstance(manifest, dict):
        raise ValueError("缺少核心清单 manifest")
    if not isinstance(games, list):
        raise ValueError("games 必须是数组")
    if len(verify_key) != 64 or any(c not in "0123456789abcdef" for c in verify_key):
        raise ValueError("verify_key 必须是 64 位 hex")
    if str(manifest.get("core_build_id") or "") != core_build_id:
        raise ValueError("manifest.core_build_id 不一致")
    if str(manifest.get("core_version") or "") != core_version:
        raise ValueError("manifest.core_version 不一致")
    host_certs = manifest.get("host_certs")
    if not isinstance(host_certs, list) or not host_certs:
        raise ValueError("核心清单缺少 host_certs（宿主签名证书 SHA-256 白名单）")
    for hc in host_certs:
        if not isinstance(hc, str) or len(hc.strip()) != 64 or any(c not in "0123456789abcdef" for c in hc.strip().lower()):
            raise ValueError("host_certs 必须是 64 位 hex 证书 SHA-256")
    _validate_schema2_manifest(manifest)
    if not verify_core_manifest(manifest, signature):
        raise ValueError("核心清单 Ed25519 验签失败")
    existing = db.query(MenuCoreBuild).filter(MenuCoreBuild.core_build_id == core_build_id).first()
    if existing is not None and existing.status == "revoked":
        raise ValueError("该核心构建已撤销，不能重新启用")
    manifest_json = canonical_manifest(manifest).decode("utf-8")
    games_json = json.dumps([str(g)[:64] for g in games if str(g).strip()], ensure_ascii=False)
    if existing is None:
        existing = MenuCoreBuild(core_build_id=core_build_id, created_at=utcnow())
        db.add(existing)
    existing.core_version = core_version
    existing.manifest_json = manifest_json
    existing.signature = signature
    existing.core_hash = core_hash
    existing.verify_key = verify_key
    existing.watermark = watermark
    existing.games_json = games_json
    existing.status = "active"
    existing.registered_by = (registered_by or "")[:64]
    db.commit()
    db.refresh(existing)
    record_event(db, "core_registered", detail=f"v{core_version}",
                 core_build_id=core_build_id, ip=ip)
    return serialize_core_build(existing)


def serialize_core_build(row: MenuCoreBuild) -> dict:
    try:
        games = json.loads(row.games_json or "[]")
    except Exception:
        games = []
    return {
        "core_build_id": row.core_build_id,
        "core_version": row.core_version,
        "core_hash": row.core_hash,
        "watermark": row.watermark,
        "games": games,
        "status": row.status,
        "registered_by": row.registered_by or "",
        "created_at": _iso(row.created_at),
        "revoked_at": _iso(row.revoked_at),
        "last_seen_at": _iso(row.last_seen_at),
        "request_count": int(row.request_count or 0),
    }


def list_core_builds(db: Session) -> list[dict]:
    rows = db.query(MenuCoreBuild).order_by(MenuCoreBuild.id.desc()).all()
    return [serialize_core_build(r) for r in rows]


def set_core_status(db: Session, core_build_id: str, status: str, admin_name: str = "", ip: str = "") -> dict | None:
    if status not in ("active", "revoked"):
        raise ValueError("状态无效")
    row = db.query(MenuCoreBuild).filter(MenuCoreBuild.core_build_id == core_build_id).first()
    if row is None:
        return None
    row.status = status
    row.revoked_at = utcnow() if status == "revoked" else None
    if status == "revoked":
        db.query(GuardSession).filter(GuardSession.core_build_id == core_build_id,
                                      GuardSession.revoked.is_(False)).update({"revoked": True})
    db.commit()
    record_event(db, "core_revoked" if status == "revoked" else "core_restored",
                 reason=admin_name or "admin", core_build_id=core_build_id, ip=ip)
    return serialize_core_build(row)


def issue_challenge(db: Session, core_build_id: str, device_id: str, install_id: str,
                    client_nonce: str = "", host_cert_sha256: str = "", ip: str = "") -> dict:
    core_build_id = (core_build_id or "").strip()[:128]
    device_id = (device_id or "").strip()[:128]
    install_id = (install_id or "").strip()[:128]
    if not core_build_id or not device_id or not install_id:
        raise HTTPException(400, "参数不完整")
    core = db.query(MenuCoreBuild).filter(MenuCoreBuild.core_build_id == core_build_id).first()
    if core is None:
        record_event(db, "guard_blocked", reason="unknown_core", core_build_id=core_build_id,
                     device_id=device_id, ip=ip)
        raise HTTPException(403, "core_unknown")
    if core.status != "active":
        record_event(db, "guard_blocked", reason="core_revoked", core_build_id=core_build_id,
                     device_id=device_id, ip=ip)
        raise HTTPException(403, "core_revoked")
    _assert_core_min_version(core, db, device_id, ip)
    _assert_host_cert(core, host_cert_sha256, db, device_id, ip)
    settings = get_settings()
    now = utcnow()
    challenge = secrets.token_hex(16)
    server_nonce = secrets.token_hex(16)
    expires = now + timedelta(seconds=max(30, int(settings.guard_challenge_ttl_seconds or 120)))
    row = GuardChallenge(
        challenge=challenge,
        core_build_id=core_build_id,
        device_id=device_id,
        install_id=install_id,
        client_nonce=(client_nonce or "")[:128],
        server_nonce=server_nonce,
        expires_at=expires,
    )
    db.add(row)
    # 顺手清理过期挑战（控制表增长）
    db.query(GuardChallenge).filter(GuardChallenge.expires_at < now).delete(synchronize_session=False)
    db.commit()
    return {
        "challenge": challenge,
        "server_nonce": server_nonce,
        "expires_at": _iso(expires),
        "core_build_id": core_build_id,
    }


def create_session(db: Session, core_build_id: str, device_id: str, install_id: str,
                   challenge: str, server_nonce: str, proof: str, host_cert_sha256: str = "",
                   ip: str = "") -> dict:
    core_build_id = (core_build_id or "").strip()[:128]
    device_id = (device_id or "").strip()[:128]
    install_id = (install_id or "").strip()[:128]
    challenge = (challenge or "").strip()
    server_nonce = (server_nonce or "").strip()
    row = db.query(GuardChallenge).filter(GuardChallenge.challenge == challenge).first()
    if row is None or row.used:
        record_event(db, "guard_blocked", reason="challenge_invalid", core_build_id=core_build_id,
                     device_id=device_id, ip=ip)
        raise HTTPException(403, "challenge_invalid")
    now = utcnow()
    if _utc(row.expires_at) <= now:
        raise HTTPException(403, "challenge_expired")
    if row.core_build_id != core_build_id or row.device_id != device_id or row.install_id != install_id \
            or row.server_nonce != server_nonce:
        raise HTTPException(403, "challenge_mismatch")
    core = db.query(MenuCoreBuild).filter(MenuCoreBuild.core_build_id == core_build_id).first()
    if core is None or core.status != "active":
        record_event(db, "guard_blocked", reason="core_revoked", core_build_id=core_build_id,
                     device_id=device_id, ip=ip)
        raise HTTPException(403, "core_revoked")
    _assert_core_min_version(core, db, device_id, ip)
    host_cert = _assert_host_cert(core, host_cert_sha256, db, device_id, ip)
    expected = expected_proof(core.verify_key, core_build_id, device_id, install_id, challenge, server_nonce, host_cert)
    if not hmac.compare_digest(expected, (proof or "").strip().lower()):
        record_event(db, "guard_blocked", reason="bad_proof", core_build_id=core_build_id,
                     device_id=device_id, ip=ip)
        raise HTTPException(403, "invalid_proof")
    session_key = derive_session_key(core.verify_key, core_build_id, device_id, install_id, challenge, server_nonce, host_cert)
    session_id = secrets.token_hex(16)
    ttl = max(60, int(get_settings().guard_session_ttl_seconds or 43200))
    expires = now + timedelta(seconds=ttl)
    row.used = True
    db.add(GuardSession(
        session_id=session_id, core_build_id=core_build_id, device_id=device_id,
        install_id=install_id, session_key=session_key, expires_at=expires, created_at=now,
    ))
    core.last_seen_at = now
    db.commit()
    return {"session_id": session_id, "expires_at": _iso(expires), "core_build_id": core_build_id}


def _check_nonce(session_id: str, nonce: str) -> bool:
    key = session_id + ":" + nonce
    now = time.time()
    with _nonce_lock:
        expired = [k for k, exp in _seen_nonces.items() if exp <= now]
        for k in expired:
            _seen_nonces.pop(k, None)
        if key in _seen_nonces:
            return False
        _seen_nonces[key] = now + 180.0
        return True


def canonical_request(method: str, full_path: str, timestamp: str, nonce: str,
                      body_sha256: str, device_id: str, core_build_id: str) -> str:
    return "\n".join([method.upper(), full_path, timestamp, nonce, body_sha256, device_id, core_build_id])


def verify_guard_request(request, raw_body: bytes, db: Session):
    """FastAPI dependency 调用：按当前模式校验请求签名；返回有效 GuardSession 或 None（log/off）。"""
    settings = get_guard_settings(db)
    mode = settings["mode"]
    headers = request.headers
    core_build_id = (headers.get(HEADER_CORE_ID) or "").strip()
    session_id = (headers.get(HEADER_SESSION) or "").strip()
    ip = getattr(request, "client", None).host if getattr(request, "client", None) else ""
    if not core_build_id or not session_id:
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="guard_required", ip=ip)
            raise HTTPException(403, "guard_required")
        return None
    session = db.query(GuardSession).filter(GuardSession.session_id == session_id).first()
    if session is None:
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="session_invalid", core_build_id=core_build_id,
                         device_id=(headers.get(HEADER_DEVICE_ID) or "")[:128], ip=ip)
            raise HTTPException(403, "guard_session_invalid")
        return None
    core = db.query(MenuCoreBuild).filter(MenuCoreBuild.core_build_id == session.core_build_id).first()
    if core is None or core.status != "active":
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="core_revoked", core_build_id=core_build_id,
                         device_id=session.device_id, ip=ip)
            raise HTTPException(403, "core_revoked")
        return None
    min_version = settings.get("min_core_version") or ""
    if min_version and _version_tuple(core.core_version) < _version_tuple(min_version):
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="core_version_too_low", core_build_id=core_build_id,
                         device_id=session.device_id, ip=ip, detail="min=" + min_version)
            raise HTTPException(403, "core_version_too_low")
        return None
    if session.revoked or _utc(session.expires_at) <= utcnow():
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="session_invalid", core_build_id=core_build_id,
                         device_id=(headers.get(HEADER_DEVICE_ID) or "")[:128], ip=ip)
            raise HTTPException(403, "guard_session_invalid")
        return None
    device_id = (headers.get(HEADER_DEVICE_ID) or "").strip()
    if core_build_id != session.core_build_id or device_id != session.device_id:
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="session_mismatch", core_build_id=core_build_id,
                         device_id=device_id[:128], ip=ip)
            raise HTTPException(403, "guard_invalid")
        return None
    timestamp = (headers.get(HEADER_TIMESTAMP) or "").strip()
    nonce = (headers.get(HEADER_NONCE) or "").strip()
    signature = (headers.get(HEADER_SIGNATURE) or "").strip().lower()
    try:
        ts_val = int(timestamp)
    except Exception:
        ts_val = 0
    now_ms = int(time.time() * 1000)
    if ts_val <= 0 or abs(now_ms - ts_val) > 120000 or len(nonce) < 12:
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="timestamp_invalid", core_build_id=core_build_id,
                         device_id=device_id[:128], ip=ip)
            raise HTTPException(403, "guard_timestamp_invalid")
        return None
    body_sha = hashlib.sha256(raw_body or b"").hexdigest()
    full_path = request.url.path + (("?" + request.url.query) if request.url.query else "")
    canonical = canonical_request(request.method, full_path, timestamp, nonce, body_sha, device_id, core_build_id)
    expected = _hmac_hex(session.session_key, canonical)
    if not hmac.compare_digest(expected, signature):
        if mode == "enforce":
            record_event(db, "guard_blocked", reason="bad_signature", core_build_id=core_build_id,
                         device_id=device_id[:128], ip=ip)
            raise HTTPException(403, "guard_invalid")
        record_event(db, "guard_blocked", reason="bad_signature_log", core_build_id=core_build_id,
                     device_id=device_id[:128], ip=ip)
        return None
    if not _check_nonce(session_id, nonce):
        record_event(db, "guard_blocked", reason="replay", core_build_id=core_build_id,
                     device_id=device_id, ip=ip)
        if mode == "enforce":
            raise HTTPException(403, "guard_replay")
        return None
    session_key_hex = session.session_key
    session.last_seen_at = utcnow()
    core.last_seen_at = session.last_seen_at
    core.request_count = int(core.request_count or 0) + 1
    db.commit()
    request.state.guard_session = session
    request.state.guard_session_key = session_key_hex
    request.state.guard_core = core
    return session


# ---------------------------------------------------------------- 响应加密（HMAC-SHA256-CTR + HMAC）
def _hmac_bytes(key: bytes, msg: bytes) -> bytes:
    return hmac.new(key, msg, hashlib.sha256).digest()


def _stream_xor(key: bytes, nonce: bytes, data: bytes) -> bytes:
    stream_key = _hmac_bytes(key, b"enc|" + nonce)
    out = bytearray(len(data))
    for i in range(0, len(data), 32):
        block = _hmac_bytes(stream_key, nonce + (i // 32).to_bytes(4, "big"))
        chunk = data[i:i + 32]
        for j, b in enumerate(chunk):
            out[i + j] = b ^ block[j]
    return bytes(out)


def encrypt_payload(scope: str, key_hex: str, plaintext: bytes) -> dict:
    key = bytes.fromhex(key_hex)
    nonce = secrets.token_bytes(16)
    ct = _stream_xor(key, nonce, plaintext)
    mac_key = _hmac_bytes(key, b"mac|" + nonce)
    tag = _hmac_bytes(mac_key, scope.encode("utf-8") + b"|" + nonce + ct)
    return {
        "guard_enc": 1,
        "scope": scope,
        "nonce": nonce.hex(),
        "ct": base64.b64encode(ct).decode("ascii"),
        "tag": tag.hex(),
    }


def decrypt_payload(scope: str, key_hex: str, envelope: dict) -> bytes:
    key = bytes.fromhex(key_hex)
    nonce = bytes.fromhex(str(envelope.get("nonce") or ""))
    ct = base64.b64decode(str(envelope.get("ct") or ""))
    tag = str(envelope.get("tag") or "")
    mac_key = _hmac_bytes(key, b"mac|" + nonce)
    expected = _hmac_bytes(mac_key, scope.encode("utf-8") + b"|" + nonce + ct).hex()
    if not hmac.compare_digest(expected, tag):
        raise ValueError("响应校验失败")
    return _stream_xor(key, nonce, ct)


# ---------------------------------------------------------------- 后台风控查询
def list_guard_events(db: Session, event_type: str = "", core_build_id: str = "",
                      device_id: str = "", page: int = 1, page_size: int = 30) -> tuple[list[dict], int]:
    q = db.query(GuardEvent)
    if event_type:
        q = q.filter(GuardEvent.event_type == event_type)
    if core_build_id:
        q = q.filter(GuardEvent.core_build_id == core_build_id)
    if device_id:
        q = q.filter(GuardEvent.device_id == device_id)
    total = int(q.count() or 0)
    page = max(1, int(page or 1))
    page_size = min(max(int(page_size or 30), 1), 100)
    rows = q.order_by(GuardEvent.id.desc()).offset((page - 1) * page_size).limit(page_size).all()
    out = [{
        "id": r.id,
        "created_at": _iso(r.created_at),
        "core_build_id": r.core_build_id or "",
        "device_id": r.device_id or "",
        "game_id": r.game_id or "",
        "event_type": r.event_type or "",
        "reason": r.reason or "",
        "detail": r.detail or "",
        "ip": r.ip or "",
    } for r in rows]
    return out, total
