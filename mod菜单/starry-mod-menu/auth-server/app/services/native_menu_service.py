from __future__ import annotations

import hashlib
import json
import logging
import math
import re
import threading
from datetime import datetime, timedelta, timezone
from typing import Any

from sqlalchemy import and_, func, or_
from sqlalchemy.orm import Session

from ..config import get_settings
from ..deviceid import is_valid_device_id, mask_device_id
from ..models import SessionToken
from ..native_menu_models import (
    NativeMenuAnnouncement,
    NativeMenuCustomAccount,
    NativeMenuDaily,
    NativeMenuDevice,
    NativeMenuFeaturePolicy,
    NativeMenuGame,
    NativeMenuPointLog,
    NativeMenuPointUnlock,
    NativeMenuPresence,
    NativeMenuVersion,
)
from ..security import utcnow
from . import wp_auth, wp_points

log = logging.getLogger(__name__)

MAX_MANIFEST_BYTES = 256 * 1024
MAX_TABS = 20
MAX_SECTIONS_PER_TAB = 50
MAX_ITEMS = 200
ITEM_TYPES = ("TOGGLE", "SLIDER", "CHOICE", "DROPDOWN", "INPUT", "ACTION", "NOTE")
STATUSES = ("pending", "approved", "rejected", "retired")


class NativeMenuValidationError(ValueError):
    """客户端上报的原生菜单清单不符合约定。"""


def _fail(message: str) -> None:
    raise NativeMenuValidationError(message)


def _text(raw: Any, name: str, *, max_len: int, required: bool = False) -> str:
    if raw is None:
        raw = ""
    if not isinstance(raw, str):
        _fail(f"{name} 必须为字符串")
    if len(raw) > max_len:
        _fail(f"{name} 过长（最多 {max_len} 字）")
    if required and not raw.strip():
        _fail(f"{name} 不能为空")
    return raw


def _int_value(raw: Any, name: str, default: int = 0, lo: int | None = None, hi: int | None = None) -> int:
    if raw is None:
        return default
    if isinstance(raw, bool):
        _fail(f"{name} 必须为整数")
    if isinstance(raw, float) and raw.is_integer():
        raw = int(raw)
    if not isinstance(raw, int):
        _fail(f"{name} 必须为整数")
    if lo is not None and raw < lo:
        _fail(f"{name} 超出范围")
    if hi is not None and raw > hi:
        _fail(f"{name} 超出范围")
    return raw


def _num(raw: Any, name: str, default: float = 0.0) -> float:
    if raw is None:
        return default
    if isinstance(raw, bool) or not isinstance(raw, (int, float)):
        _fail(f"{name} 必须为数字")
    value = float(raw)
    if not math.isfinite(value):
        _fail(f"{name} 必须为有限数字")
    return value


def _boolean(raw: Any, name: str, default: bool = False) -> bool:
    if raw is None:
        return default
    if not isinstance(raw, bool):
        _fail(f"{name} 必须为布尔值")
    return raw


def _string_list(raw: Any, name: str, *, max_items: int = 40, max_len: int = 64) -> list[str]:
    if raw is None:
        return []
    if not isinstance(raw, list) or len(raw) > max_items:
        _fail(f"{name} 必须为不超过 {max_items} 项的数组")
    out: list[str] = []
    for i, value in enumerate(raw):
        out.append(_text(value, f"{name}[{i}]", max_len=max_len))
    return out


def _normalize_confirm(raw: Any, where: str) -> dict | None:
    if raw is None:
        return None
    if not isinstance(raw, dict):
        _fail(f"{where}.confirm 必须为对象或 null")
    return {
        "title": _text(raw.get("title"), f"{where}.confirm.title", max_len=128),
        "text": _text(raw.get("text"), f"{where}.confirm.text", max_len=512),
        "confirmLabel": _text(raw.get("confirmLabel"), f"{where}.confirm.confirmLabel", max_len=64),
        "danger": _boolean(raw.get("danger"), f"{where}.confirm.danger", False),
    }


def _normalize_item(raw: Any, where: str, seen_ids: set[str], seen_actions: set[str]) -> dict:
    if not isinstance(raw, dict):
        _fail(f"{where} 必须为对象")
    item_id = _text(raw.get("id"), f"{where}.id", max_len=128, required=True)
    if item_id in seen_ids:
        _fail(f"重复的功能 id: {item_id}")
    seen_ids.add(item_id)
    type_name = _text(raw.get("type"), f"{where}.type", max_len=16, required=True).upper()
    if type_name not in ITEM_TYPES:
        _fail(f"{where}.type 未知: {type_name}")
    action_id = _text(raw.get("actionId"), f"{where}.actionId", max_len=128)
    if type_name not in ("NOTE", "INPUT", "DROPDOWN") and not action_id.strip():
        _fail(f"{where}.actionId 不能为空")
    if action_id:
        if action_id in seen_actions:
            _fail(f"重复的 actionId: {action_id}")
        seen_actions.add(action_id)

    max_length = _int_value(raw.get("maxLength"), f"{where}.maxLength", 32, 1, 4096)
    default_value = raw.get("defaultValue")
    min_value = _num(raw.get("min"), f"{where}.min", 0.0)
    max_value = _num(raw.get("max"), f"{where}.max", 0.0)
    step = _num(raw.get("step"), f"{where}.step", 1.0)
    decimals = _int_value(raw.get("decimals"), f"{where}.decimals", 0, 0, 3)

    options_raw = raw.get("options")
    if options_raw is None:
        options_raw = []
    if not isinstance(options_raw, list) or len(options_raw) > 200:
        _fail(f"{where}.options 必须为不超过 200 项的数组")
    options: list[dict] = []
    option_values: set[str] = set()
    for oi, opt in enumerate(options_raw):
        if not isinstance(opt, dict):
            _fail(f"{where}.options[{oi}] 必须为对象")
        value = _text(opt.get("value"), f"{where}.options[{oi}].value", max_len=128, required=True)
        label = _text(opt.get("label"), f"{where}.options[{oi}].label", max_len=128, required=True)
        if value in option_values:
            _fail(f"{where}.options 重复 value: {value}")
        option_values.add(value)
        options.append({"value": value, "label": label})

    confirm = _normalize_confirm(raw.get("confirm"), where)

    if type_name == "TOGGLE":
        if not isinstance(default_value, bool):
            _fail(f"{where}.defaultValue: TOGGLE 必须为布尔值")
    elif type_name == "SLIDER":
        if not (max_value > min_value):
            _fail(f"{where}: SLIDER 的 max 必须大于 min")
        if not (step > 0):
            _fail(f"{where}: SLIDER 的 step 必须大于 0")
        if isinstance(default_value, bool) or not isinstance(default_value, (int, float)):
            _fail(f"{where}.defaultValue: SLIDER 必须为数字")
        default_value = float(default_value)
        if default_value < min_value or default_value > max_value:
            _fail(f"{where}.defaultValue: SLIDER 超出 min/max 范围")
    elif type_name == "CHOICE":
        if len(options) < 2:
            _fail(f"{where}: CHOICE 至少需要两个选项")
        if not isinstance(default_value, str) or default_value not in option_values:
            _fail(f"{where}.defaultValue: CHOICE 必须为已有选项 value")
    elif type_name == "DROPDOWN":
        if len(options) < 2:
            _fail(f"{where}: DROPDOWN 至少需要两个选项")
        if not isinstance(default_value, str) or default_value not in option_values:
            _fail(f"{where}.defaultValue: DROPDOWN 必须为已有选项 value")
    elif type_name == "INPUT":
        if default_value is None:
            default_value = ""
        if not isinstance(default_value, str):
            _fail(f"{where}.defaultValue: INPUT 必须为字符串")
        if len(default_value) > max_length:
            _fail(f"{where}.defaultValue: INPUT 超过 maxLength")
    elif type_name == "ACTION":
        if not _text(raw.get("buttonLabel"), f"{where}.buttonLabel", max_len=64, required=True).strip():
            _fail(f"{where}.buttonLabel 不能为空")
    elif type_name == "NOTE":
        default_value = None

    return {
        "id": item_id,
        "type": type_name,
        "actionId": action_id,
        "label": _text(raw.get("label"), f"{where}.label", max_len=128, required=True),
        "description": _text(raw.get("description"), f"{where}.description", max_len=512),
        "tag": _text(raw.get("tag"), f"{where}.tag", max_len=64),
        "badge": _text(raw.get("badge"), f"{where}.badge", max_len=64),
        "defaultValue": default_value,
        "min": min_value,
        "max": max_value,
        "step": step,
        "unit": _text(raw.get("unit"), f"{where}.unit", max_len=16),
        "decimals": decimals,
        "options": options,
        "maxLength": max_length,
        "placeholder": _text(raw.get("placeholder"), f"{where}.placeholder", max_len=128),
        "buttonLabel": _text(raw.get("buttonLabel"), f"{where}.buttonLabel", max_len=64),
        "inputItemId": _text(raw.get("inputItemId"), f"{where}.inputItemId", max_len=128),
        "tone": _text(raw.get("tone"), f"{where}.tone", max_len=16).upper() or "GHOST",
        "confirm": confirm,
        "risk": _text(raw.get("risk"), f"{where}.risk", max_len=16).upper() or "LOW",
        "requires": _string_list(raw.get("requires"), f"{where}.requires"),
        "unavailableReason": _text(raw.get("unavailableReason"), f"{where}.unavailableReason", max_len=128),
    }


def normalize_manifest(raw: Any) -> dict:
    """把客户端上报的清单归一成固定字段结构（未知字段忽略，便于内容指纹稳定）。"""
    if not isinstance(raw, dict):
        _fail("manifest 必须为对象")
    tabs_raw = raw.get("tabs")
    if not isinstance(tabs_raw, list) or not tabs_raw:
        _fail("manifest.tabs 不能为空")
    if len(tabs_raw) > MAX_TABS:
        _fail(f"manifest.tabs 超过 {MAX_TABS} 个")

    seen_ids: set[str] = set()
    seen_actions: set[str] = set()
    all_items: list[dict] = []
    tabs: list[dict] = []
    for ti, tab in enumerate(tabs_raw):
        where = f"tabs[{ti}]"
        if not isinstance(tab, dict):
            _fail(f"{where} 必须为对象")
        sections_raw = tab.get("sections")
        if not isinstance(sections_raw, list) or len(sections_raw) > MAX_SECTIONS_PER_TAB:
            _fail(f"{where}.sections 必须为不超过 {MAX_SECTIONS_PER_TAB} 项的数组")
        sections: list[dict] = []
        for si, section in enumerate(sections_raw):
            sw = f"{where}.sections[{si}]"
            if not isinstance(section, dict):
                _fail(f"{sw} 必须为对象")
            items_raw = section.get("items")
            if items_raw is None:
                items_raw = []
            if not isinstance(items_raw, list):
                _fail(f"{sw}.items 必须为数组")
            items: list[dict] = []
            for ii, item in enumerate(items_raw):
                iw = f"{sw}.items[{ii}]"
                norm_item = _normalize_item(item, iw, seen_ids, seen_actions)
                items.append(norm_item)
                all_items.append(norm_item)
                if len(all_items) > MAX_ITEMS:
                    _fail(f"manifest 功能项超过 {MAX_ITEMS} 个")
            sections.append({
                "id": _text(section.get("id"), f"{sw}.id", max_len=64, required=True),
                "title": _text(section.get("title"), f"{sw}.title", max_len=128, required=True),
                "items": items,
            })
        tabs.append({
            "id": _text(tab.get("id"), f"{where}.id", max_len=64, required=True),
            "label": _text(tab.get("label"), f"{where}.label", max_len=128, required=True),
            "iconKey": _text(tab.get("iconKey"), f"{where}.iconKey", max_len=64),
            "accentKey": _text(tab.get("accentKey"), f"{where}.accentKey", max_len=64),
            "kicker": _text(tab.get("kicker"), f"{where}.kicker", max_len=128),
            "desc": _text(tab.get("desc"), f"{where}.desc", max_len=512),
            "subtitle": _text(tab.get("subtitle"), f"{where}.subtitle", max_len=256),
            "sections": sections,
        })

    by_id = {item["id"]: item for item in all_items}
    for item in all_items:
        bound = item.get("inputItemId") or ""
        if bound and (bound not in by_id or by_id[bound]["type"] not in ("INPUT", "DROPDOWN")):
            _fail(f"item {item['id']}: inputItemId 必须指向 INPUT 或 DROPDOWN 项")

    return {
        "schemaVersion": _int_value(raw.get("schemaVersion"), "manifest.schemaVersion", 1, 0, 100000),
        "gameId": _text(raw.get("gameId"), "manifest.gameId", max_len=64, required=True),
        "gameName": _text(raw.get("gameName"), "manifest.gameName", max_len=128),
        "title": _text(raw.get("title"), "manifest.title", max_len=128),
        "subtitle": _text(raw.get("subtitle"), "manifest.subtitle", max_len=256),
        "versionLabel": _text(raw.get("versionLabel"), "manifest.versionLabel", max_len=128),
        "tabs": tabs,
    }


def canonical_json(value: Any) -> str:
    """排序键 + 无空白 + UTF-8 原文，跨端一致的内容指纹输入。"""
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False)


def manifest_fingerprint(normalized: dict) -> str:
    return hashlib.sha256(canonical_json(normalized).encode("utf-8")).hexdigest()


_DEFINITION_FIELDS = (
    "type", "actionId", "defaultValue", "min", "max", "step", "unit", "decimals",
    "options", "maxLength", "placeholder", "buttonLabel", "inputItemId", "tone",
    "confirm", "risk", "requires", "unavailableReason",
)


def feature_signature(item: dict) -> str:
    """动作定义指纹：只看行为/范围，改名和文案不算定义变化。"""
    definition = {key: item.get(key) for key in _DEFINITION_FIELDS}
    return hashlib.sha256(canonical_json(definition).encode("utf-8")).hexdigest()


def derive_features(normalized: dict) -> list[dict]:
    features: list[dict] = []
    for tab in normalized.get("tabs", []):
        for section in tab.get("sections", []):
            for item in section.get("items", []):
                if item["type"] == "NOTE":
                    continue
                features.append({
                    "key": item["id"],
                    "type": item["type"],
                    "label": item["label"],
                    "description": item.get("description", ""),
                    "tab": tab["id"],
                    "tabLabel": tab.get("label", ""),
                    "section": section["id"],
                    "sectionTitle": section.get("title", ""),
                    "actionId": item.get("actionId", ""),
                    "inputItemId": item.get("inputItemId", ""),
                    "signature": feature_signature(item),
                })
    return features


def _block_signature(members: list[dict]) -> str:
    payload = canonical_json([[m.get("key", ""), m.get("signature", "")] for m in members])
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


def build_feature_blocks(features: list[dict]) -> list[dict]:
    """把挂在 INPUT / DROPDOWN 上的 ACTION 合回同一个「功能块」。

    本地 MenuContentBody 会把 inputItemId 指向 INPUT / DROPDOWN 的 ACTION 隐藏，并把它的按钮
    绑进那张卡片，所以 8 个 MenuItem 在界面上是 7 张卡。这个函数只对
    INPUT / DROPDOWN + 绑定 ACTION 这两种情况合并；其它功能仍一项一块。
    """
    by_key = {f.get("key"): f for f in features}
    bound: dict[str, list[dict]] = {}
    for f in features:
        if f.get("type") == "ACTION":
            target = f.get("inputItemId") or ""
            if target and by_key.get(target, {}).get("type") in ("INPUT", "DROPDOWN"):
                bound.setdefault(target, []).append(f)
    hidden = {m["key"] for arr in bound.values() for m in arr}
    blocks: list[dict] = []
    for f in features:
        key = f.get("key", "")
        if key in hidden:
            continue
        members = [f]
        if f.get("type") in ("INPUT", "DROPDOWN") and bound.get(key):
            members = [f] + bound[key]
        block = dict(f)
        block["member_keys"] = [m.get("key", "") for m in members]
        block["members"] = [
            {"key": m.get("key", ""), "type": m.get("type", ""), "label": m.get("label", ""),
             "allowed": bool(m.get("allowed", False))}
            for m in members
        ]
        block["labels"] = [m.get("label", "") for m in members]
        block["descriptions"] = [m.get("description", "") for m in members]
        block["signature"] = f.get("signature", "") if len(members) == 1 else _block_signature(members)
        block["allowed"] = all(bool(m.get("allowed", False)) for m in members)
        blocks.append(block)
    return blocks


def _now() -> datetime:
    return datetime.now(timezone.utc)


AUTH_MODE_OPEN = "off"
AUTH_MODE_ACCOUNT = "account"
AUTH_MODES = (AUTH_MODE_OPEN, AUTH_MODE_ACCOUNT)

UNLOCK_FREE = "free"
UNLOCK_VIP = "vip"
UNLOCK_CUSTOM = "custom"
UNLOCK_POINTS = "points"
UNLOCK_TYPES = (UNLOCK_FREE, UNLOCK_VIP, UNLOCK_CUSTOM, UNLOCK_POINTS)
POINTS_MODE_DAY = "day"
POINTS_MODE_PERMANENT = "permanent"
POINTS_MODES = (POINTS_MODE_DAY, POINTS_MODE_PERMANENT)
DAY_UNLOCK_HOURS = 24
MAX_CUSTOM_EMAILS = 200
_EMAIL_RE = re.compile(r"^[^@\s]+@[^@\s]+\.[^@\s]+$")
_points_lock = threading.Lock()


class NativeMenuAuthError(ValueError):
    """账号会话无效/过期/不匹配（路由按 401 处理）。"""


def _game_auth_mode(game: NativeMenuGame | None) -> str:
    """新菜单登录模式两态：off=免登录（默认，不强制登录）/ account=账号登录（未登录锁功能）。"""
    mode = (getattr(game, "auth_mode", None) or "").strip().lower()
    return mode if mode in AUTH_MODES else AUTH_MODE_OPEN


GAME_CHANNELS_MAX = 12


def _request_updates_enabled(game: NativeMenuGame | None) -> bool:
    value = getattr(game, "request_updates_enabled", True)
    return not (value is False or value == 0)


def _channels_of_game(game: NativeMenuGame | None) -> list[str]:
    raw = getattr(game, "channels_json", None)
    if not raw:
        return []
    try:
        arr = json.loads(raw)
    except Exception:
        return []
    if not isinstance(arr, list):
        return []
    out: list[str] = []
    for item in arr:
        value = str(item or "").strip()[:64]
        if value and value not in out:
            out.append(value)
        if len(out) >= GAME_CHANNELS_MAX:
            break
    return out


def _normalize_game_channels(raw: list | None) -> list[str]:
    out: list[str] = []
    for item in raw or []:
        value = str(item or "").strip()
        if not value:
            continue
        if len(value) > 64:
            raise NativeMenuValidationError("游戏渠道名称最多 64 个字")
        if value not in out:
            out.append(value)
        if len(out) > GAME_CHANNELS_MAX:
            raise NativeMenuValidationError("游戏渠道最多配置 12 个")
    return out


def _serialize_game(game: NativeMenuGame) -> dict:
    return {
        "game_id": game.game_id,
        "name": game.name or game.game_id,
        "enabled": bool(game.enabled),
        "auth_mode": _game_auth_mode(game),
        "download_url": game.download_url or "",
        "channels": _channels_of_game(game),
        "request_updates_enabled": _request_updates_enabled(game),
        "created_at": _iso(game.created_at),
        "updated_at": _iso(game.updated_at),
        "last_reported_at": _iso(game.last_reported_at),
    }


def _validate_download_url(raw: str | None) -> str | None:
    value = str(raw or "").strip()
    if not value:
        return None
    if len(value) > 2048:
        raise NativeMenuValidationError("下载渠道内容过长（最多 2048 字符）")
    if value.startswith("["):
        try:
            arr = json.loads(value)
        except Exception:
            raise NativeMenuValidationError("下载渠道格式不正确")
        if not isinstance(arr, list):
            raise NativeMenuValidationError("下载渠道格式不正确")
        clean: list[dict] = []
        for item in arr:
            if not isinstance(item, dict):
                continue
            name = str(item.get("name") or "其它").strip()[:32] or "其它"
            url = str(item.get("url") or "").strip()
            if not url:
                continue
            if len(url) > 1024:
                raise NativeMenuValidationError("下载链接过长")
            clean.append({"name": name, "url": url})
            if len(clean) >= 3:
                break
        return json.dumps(clean, ensure_ascii=False) if clean else None
    return value


def _iso(value: datetime | None) -> str | None:
    return value.isoformat() if value is not None else None


def _version_summary(v: NativeMenuVersion) -> dict:
    return {
        "id": v.id,
        "game_id": v.game_id,
        "fingerprint": v.fingerprint,
        "version_label": v.version_label or "",
        "app_version_name": v.app_version_name or "",
        "app_version_code": v.app_version_code or 0,
        "feature_count": len(build_feature_blocks(_features(v))),
        "status": v.status,
        "review_note": v.review_note or "",
        "reviewed_by": v.reviewed_by or "",
        "reviewed_at": _iso(v.reviewed_at),
        "created_at": _iso(v.created_at),
        "first_reported_at": _iso(v.first_reported_at),
        "last_reported_at": _iso(v.last_reported_at),
        "report_count": v.report_count or 0,
    }


def _features(v: NativeMenuVersion) -> list[dict]:
    try:
        data = json.loads(v.features_json or "[]")
    except ValueError:
        data = []
    if isinstance(data, list) and data and all("inputItemId" in f for f in data):
        return data
    # 兼容旧版本：2026-12-17 之前落库的 features_json 没有 inputItemId，从不可变 manifest 重算。
    try:
        manifest = json.loads(v.manifest_json or "{}")
        if isinstance(manifest, dict) and manifest.get("tabs") is not None:
            rebuilt = derive_features(manifest)
            if rebuilt:
                return rebuilt
    except ValueError:
        pass
    return data if isinstance(data, list) else []


def _policy_map(db: Session, version_id: int) -> dict[str, bool]:
    rows = (
        db.query(NativeMenuFeaturePolicy)
        .filter(NativeMenuFeaturePolicy.version_id == version_id)
        .all()
    )
    return {r.feature_key: bool(r.allowed) for r in rows}


def _allowed_keys(db: Session, v: NativeMenuVersion) -> list[str]:
    if v.status != "approved":
        return []
    policies = _policy_map(db, v.id)
    return [f["key"] for f in _features(v) if policies.get(f["key"], False)]


def _policy_rows(db: Session, version_id: int) -> dict[str, NativeMenuFeaturePolicy]:
    rows = (
        db.query(NativeMenuFeaturePolicy)
        .filter(NativeMenuFeaturePolicy.version_id == version_id)
        .all()
    )
    return {r.feature_key: r for r in rows}


def _policy_rule(row: NativeMenuFeaturePolicy | None) -> dict:
    """把一个功能策略行规整成解锁配置（未知值回落 free）。"""
    if row is None:
        return {"type": UNLOCK_FREE}
    kind = (getattr(row, "unlock_type", None) or UNLOCK_FREE).strip().lower()
    if kind not in UNLOCK_TYPES:
        kind = UNLOCK_FREE
    if kind == UNLOCK_FREE:
        return {"type": UNLOCK_FREE}
    if kind == UNLOCK_VIP:
        return {"type": UNLOCK_VIP, "vip_level": int(getattr(row, "vip_level", 0) or 0)}
    if kind == UNLOCK_POINTS:
        return {
            "type": UNLOCK_POINTS,
            "points_cost": int(getattr(row, "points_cost", 0) or 0),
            "points_mode": (getattr(row, "points_mode", "") or "").strip().lower(),
        }
    return {"type": UNLOCK_CUSTOM}


def _vip_level_names() -> dict[int, str]:
    """当前社区启用的会员等级 {level: name}；社区库不可用时返回空（不阻断主流程）。"""
    try:
        levels = wp_auth.list_vip_levels()
    except wp_auth.WpLookupError:
        return {}
    out: dict[int, str] = {}
    for item in levels:
        try:
            lvl = int(item.get("level") or 0)
        except (TypeError, ValueError):
            continue
        if lvl > 0 and item.get("enabled"):
            out[lvl] = str(item.get("name") or f"VIP{lvl}")
    return out


def _feature_rules(db: Session, v: NativeMenuVersion | None) -> dict[str, dict]:
    """下发给客户端的解锁规则（只含非免费项）：key -> {type, vip_level?, vip_name?, points_cost?, points_mode?}。"""
    if v is None:
        return {}
    rows = _policy_rows(db, v.id)
    names: dict[int, str] | None = None
    out: dict[str, dict] = {}
    for f in _features(v):
        key = f.get("key", "")
        rule = _policy_rule(rows.get(key))
        if rule["type"] == UNLOCK_FREE:
            continue
        item = dict(rule)
        if rule["type"] == UNLOCK_VIP:
            if names is None:
                names = _vip_level_names()
            item["vip_name"] = names.get(int(rule.get("vip_level") or 0), "")
        out[key] = item
    return out


def _latest_approved(db: Session, game_id: str, exclude_id: int | None = None) -> NativeMenuVersion | None:
    q = db.query(NativeMenuVersion).filter(
        NativeMenuVersion.game_id == game_id, NativeMenuVersion.status == "approved"
    )
    if exclude_id is not None:
        q = q.filter(NativeMenuVersion.id != exclude_id)
    return q.order_by(
        func.coalesce(NativeMenuVersion.reviewed_at, NativeMenuVersion.created_at).desc(),
        NativeMenuVersion.id.desc(),
    ).first()


def _diff(candidate: list[dict], baseline: list[dict]) -> dict:
    base_map = {f["key"]: f for f in baseline}
    cand_map = {f["key"]: f for f in candidate}
    out = {
        "added": [], "removed": [], "renamed": [], "changed": [], "copy_changed": [], "unchanged": [],
    }
    for f in candidate:
        key = f["key"]
        b = base_map.get(key)
        if b is None:
            out["added"].append(key)
        elif f.get("signature") != b.get("signature"):
            out["changed"].append(key)
        elif f.get("label") != b.get("label") or f.get("labels") != b.get("labels"):
            out["renamed"].append(key)
        elif f.get("description", "") != b.get("description", "") or f.get("descriptions") != b.get("descriptions"):
            out["copy_changed"].append(key)
        else:
            out["unchanged"].append(key)
    for key in base_map:
        if key not in cand_map:
            out["removed"].append(key)
    return out


def _device_dict(d: NativeMenuDevice) -> dict:
    return {
        "device_id": d.device_id,
        "first_reported_at": _iso(d.first_reported_at),
        "last_reported_at": _iso(d.last_reported_at),
        "report_count": d.report_count or 0,
    }


def get_version_detail(db: Session, version_id: int) -> dict | None:
    v = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == version_id).first()
    if v is None:
        return None
    feats = _features(v)
    policy_rows = _policy_rows(db, v.id)
    custom_rows = (
        db.query(NativeMenuCustomAccount)
        .filter(NativeMenuCustomAccount.version_id == v.id)
        .order_by(NativeMenuCustomAccount.id.asc())
        .all()
    )
    custom_by_key: dict[str, list[dict]] = {}
    for c in custom_rows:
        custom_by_key.setdefault(c.feature_key, []).append(
            {"email": c.email, "wp_user_id": int(c.wp_user_id)}
        )
    for f in feats:
        row = policy_rows.get(f.get("key", ""))
        rule = _policy_rule(row)
        f["allowed"] = bool(row.allowed) if row is not None else False
        f["unlock_type"] = rule["type"]
        f["vip_level"] = int(rule.get("vip_level", 0))
        f["points_cost"] = int(rule.get("points_cost", 0))
        f["points_mode"] = rule.get("points_mode", "")
    blocks = build_feature_blocks(feats)
    for b in blocks:
        member_keys = b.get("member_keys") or [b.get("key", "")]
        row = policy_rows.get(member_keys[0]) if member_keys else None
        rule = _policy_rule(row)
        b["unlock_type"] = rule["type"]
        b["vip_level"] = int(rule.get("vip_level", 0))
        b["points_cost"] = int(rule.get("points_cost", 0))
        b["points_mode"] = rule.get("points_mode", "")
        accounts: list[dict] = []
        seen_uids: set[int] = set()
        for key in member_keys:
            for acc in custom_by_key.get(key, []):
                uid = int(acc.get("wp_user_id") or 0)
                if uid and uid not in seen_uids:
                    seen_uids.add(uid)
                    accounts.append(acc)
        b["custom_accounts"] = accounts
    baseline = _latest_approved(db, v.game_id, exclude_id=v.id)
    baseline_features = _features(baseline) if baseline is not None else []
    baseline_blocks = build_feature_blocks(baseline_features)
    diff = _diff(blocks, baseline_blocks)
    device_count = (
        db.query(func.count(NativeMenuDevice.id))
        .filter(NativeMenuDevice.version_id == v.id)
        .scalar()
        or 0
    )
    try:
        manifest = json.loads(v.manifest_json or "{}")
    except ValueError:
        manifest = {}
    data = _version_summary(v)
    data.update({
        "device_count": int(device_count),
        "feature_count": len(blocks),
        "item_count": len(feats),
        "features": feats,
        "blocks": blocks,
        "diff": diff,
        "baseline": None if baseline is None else {
            "id": baseline.id,
            "fingerprint": baseline.fingerprint,
            "version_label": baseline.version_label or "",
            "feature_count": len(baseline_blocks),
            "reviewed_at": _iso(baseline.reviewed_at),
        },
        "manifest": manifest,
    })
    return data


def submit_report(db: Session, manifest_raw: Any, device_id: str,
                  app_version_name: str = "", app_version_code: int = 0) -> dict:
    """客户端上报清单：按指纹去重入库，未审核不改变任何放行。"""
    device = _text(device_id, "device_id", max_len=128, required=True).strip()
    norm = normalize_manifest(manifest_raw)
    fingerprint = manifest_fingerprint(norm)
    features = derive_features(norm)
    block_count = len(build_feature_blocks(features))
    now = _now()
    game_id = norm["gameId"]

    game = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()
    if game is None:
        game = NativeMenuGame(
            game_id=game_id, name=norm.get("gameName") or norm.get("title") or game_id,
            channels_json="[]", request_updates_enabled=True,
            created_at=now, last_reported_at=now)
        db.add(game)
        db.flush()
    else:
        if norm.get("gameName"):
            game.name = norm["gameName"]
        game.last_reported_at = now
        game.updated_at = now

    v = (
        db.query(NativeMenuVersion)
        .filter(NativeMenuVersion.game_id == game_id, NativeMenuVersion.fingerprint == fingerprint)
        .first()
    )
    if v is None:
        v = NativeMenuVersion(
            game_id=game_id,
            fingerprint=fingerprint,
            version_label=norm.get("versionLabel", ""),
            app_version_name=(app_version_name or "")[:64],
            app_version_code=int(app_version_code or 0),
            manifest_json=canonical_json(norm),
            features_json=json.dumps(features, ensure_ascii=False, sort_keys=True, separators=(",", ":")),
            feature_count=block_count,
            status="pending",
            review_note="",
            created_at=now,
            updated_at=now,
            first_reported_at=now,
            last_reported_at=now,
            report_count=0,
        )
        db.add(v)
        db.flush()

        # 新功能默认关闭；同 key 且动作定义未变（signature 相同）的旧功能沿用已发布版本开关。
        baseline = _latest_approved(db, game_id, exclude_id=v.id)
        base_allowed: dict[str, bool] = {}
        base_sig: dict[str, str] = {}
        base_rows: dict[str, NativeMenuFeaturePolicy] = {}
        base_custom: dict[str, list[NativeMenuCustomAccount]] = {}
        if baseline is not None:
            base_allowed = _policy_map(db, baseline.id)
            base_rows = _policy_rows(db, baseline.id)
            base_sig = {f["key"]: f.get("signature", "") for f in _features(baseline)}
            for c in db.query(NativeMenuCustomAccount).filter(
                    NativeMenuCustomAccount.version_id == baseline.id).all():
                base_custom.setdefault(c.feature_key, []).append(c)
        for f in features:
            same_def = bool(
                baseline is not None
                and f["key"] in base_sig
                and base_sig[f["key"]] == f.get("signature", "")
            )
            inherited = bool(same_def and base_allowed.get(f["key"], False))
            src = base_rows.get(f["key"]) if same_def else None
            src_rule = _policy_rule(src)
            db.add(NativeMenuFeaturePolicy(
                version_id=v.id,
                feature_key=f["key"],
                allowed=inherited,
                unlock_type=src_rule["type"],
                vip_level=int(src_rule.get("vip_level", 0)),
                points_cost=int(src_rule.get("points_cost", 0)),
                points_mode=str(src_rule.get("points_mode", "")),
                updated_at=now,
            ))
            if src_rule["type"] == UNLOCK_CUSTOM:
                for c in base_custom.get(f["key"], []):
                    db.add(NativeMenuCustomAccount(
                        version_id=v.id,
                        feature_key=f["key"],
                        wp_user_id=int(c.wp_user_id),
                        email=c.email or "",
                    ))

    if (v.feature_count or 0) != block_count:
        v.feature_count = block_count  # 旧数据回填为功能块口径
    v.report_count = (v.report_count or 0) + 1
    v.last_reported_at = now
    if v.first_reported_at is None:
        v.first_reported_at = now

    dev = (
        db.query(NativeMenuDevice)
        .filter(NativeMenuDevice.version_id == v.id, NativeMenuDevice.device_id == device)
        .first()
    )
    if dev is None:
        db.add(NativeMenuDevice(version_id=v.id, device_id=device, first_reported_at=now,
                               last_reported_at=now, report_count=1))
    else:
        dev.report_count = (dev.report_count or 0) + 1
        dev.last_reported_at = now

    db.commit()
    db.refresh(v)

    return {
        "fingerprint": v.fingerprint,
        "version_id": v.id,
        "status": v.status,
        "version_label": v.version_label or "",
        "feature_count": len(build_feature_blocks(_features(v))),
        "allowed": _allowed_keys(db, v) if bool(game.enabled) else [],
        "game_enabled": bool(game.enabled),
        "auth_mode": _game_auth_mode(game),
        "feature_rules": _feature_rules(db, v),
    }


def entitlement(db: Session, game_id: str, fingerprint: str) -> dict:
    game = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()
    game_enabled = True if game is None else bool(game.enabled)
    auth_mode = _game_auth_mode(game)
    v = (
        db.query(NativeMenuVersion)
        .filter(NativeMenuVersion.game_id == game_id, NativeMenuVersion.fingerprint == fingerprint)
        .first()
    )
    if v is None:
        return {
            "game_id": game_id, "fingerprint": fingerprint, "status": "unknown",
            "version_id": None, "version_label": "", "feature_count": 0,
            "allowed": [], "game_enabled": game_enabled, "auth_mode": auth_mode,
            "feature_rules": {},
            "updated_at": None,
        }
    return {
        "game_id": game_id,
        "fingerprint": fingerprint,
        "status": v.status,
        "version_id": v.id,
        "version_label": v.version_label or "",
        "feature_count": len(build_feature_blocks(_features(v))),
        "allowed": _allowed_keys(db, v) if game_enabled else [],
        "game_enabled": game_enabled,
        "auth_mode": auth_mode,
        "feature_rules": _feature_rules(db, v),
        "updated_at": _iso(v.updated_at or v.reviewed_at or v.created_at),
    }


def list_games(db: Session, q: str = "", state: str = "published",
               page: int = 1, page_size: int = 20) -> tuple[list[dict], int]:
    # 与旧「游戏列表」一致：按游戏创建时间倒序，同一时间按自增 id 倒序；
    # 不使用菜单版本/最近上报时间排序。
    rows = (
        db.query(NativeMenuGame)
        .order_by(NativeMenuGame.created_at.desc(), NativeMenuGame.id.desc())
        .all()
    )
    counts: dict[str, dict[str, int]] = {}
    for gid, st, cnt in (
        db.query(NativeMenuVersion.game_id, NativeMenuVersion.status, func.count(NativeMenuVersion.id))
        .group_by(NativeMenuVersion.game_id, NativeMenuVersion.status)
        .all()
    ):
        counts.setdefault(gid, {})[st] = int(cnt)
    latest: dict[str, NativeMenuVersion] = {}
    for v in db.query(NativeMenuVersion).order_by(NativeMenuVersion.id.desc()).all():
        latest.setdefault(v.game_id, v)

    qq = (q or "").strip().lower()
    out: list[dict] = []
    for g in rows:
        c = counts.get(g.game_id, {})
        approved = c.get("approved", 0)
        pending = c.get("pending", 0)
        row = {
            "game_id": g.game_id,
            "name": g.name or g.game_id,
            "enabled": bool(g.enabled),
            "auth_mode": _game_auth_mode(g),
            "download_url": g.download_url or "",
            "channels": _channels_of_game(g),
            "request_updates_enabled": _request_updates_enabled(g),
            "created_at": _iso(g.created_at),
            "updated_at": _iso(g.updated_at),
            "last_reported_at": _iso(g.last_reported_at),
            "version_count": sum(c.values()),
            "pending_count": pending,
            "approved_count": approved,
            "rejected_count": c.get("rejected", 0),
            "retired_count": c.get("retired", 0),
            "has_pending": pending > 0,
            "has_approved": approved > 0,
        }
        lv = latest.get(g.game_id)
        if lv is not None:
            row["latest_version_id"] = lv.id
            row["latest_version_label"] = lv.version_label or ""
            row["latest_status"] = lv.status
            row["latest_report_at"] = _iso(lv.last_reported_at)
        if qq and qq not in (g.game_id + " " + (g.name or "")).lower():
            continue
        if state == "published" and approved <= 0:
            continue
        if state == "pending" and (approved > 0 or pending <= 0):
            continue
        out.append(row)

    total = len(out)
    page = max(int(page), 1)
    page_size = min(max(int(page_size), 1), 100)
    start = (page - 1) * page_size
    return out[start:start + page_size], total


def set_game_enabled(db: Session, game_id: str, enabled: bool) -> dict | None:
    """设置「游戏状态」总开关；停止后该游戏全部版本、全部功能不可用。"""
    g = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()
    if g is None:
        return None
    g.enabled = bool(enabled)
    g.updated_at = _now()
    db.commit()
    db.refresh(g)
    return _serialize_game(g)


def set_game_auth_mode(db: Session, game_id: str, auth_mode: str) -> dict | None:
    """设置「登录模式」：off=免登录（仍可自愿登录），account=账号登录（新菜单无卡密）。"""
    mode = (auth_mode or "").strip().lower()
    if mode not in AUTH_MODES:
        raise NativeMenuValidationError("登录模式只能是 off 或 account")
    g = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()
    if g is None:
        return None
    g.auth_mode = mode
    g.updated_at = _now()
    db.commit()
    db.refresh(g)
    return _serialize_game(g)


def get_game_detail(db: Session, game_id: str) -> dict | None:
    g = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()
    return _serialize_game(g) if g is not None else None


def update_game(db: Session, game_id: str, payload: dict) -> dict | None:
    """编辑游戏（新）：基础信息 / 下载渠道 / 游戏渠道 / 请求更新同一接口保存。"""
    g = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()
    if g is None:
        return None
    if payload.get("name") is not None:
        name = str(payload.get("name") or "").strip()[:128]
        if not name:
            raise NativeMenuValidationError("游戏名称不能为空")
        g.name = name
    if payload.get("auth_mode") is not None:
        mode = str(payload.get("auth_mode") or "").strip().lower()
        if mode not in AUTH_MODES:
            raise NativeMenuValidationError("登录模式只能选免登录或账号登录")
        g.auth_mode = mode
    if payload.get("enabled") is not None:
        g.enabled = bool(payload.get("enabled"))
    if payload.get("download_url") is not None:
        g.download_url = _validate_download_url(payload.get("download_url"))
    if payload.get("channels") is not None:
        chans = _normalize_game_channels(payload.get("channels"))
        g.channels_json = json.dumps(chans, ensure_ascii=False)
    if payload.get("request_updates_enabled") is not None:
        g.request_updates_enabled = bool(payload.get("request_updates_enabled"))
    g.updated_at = _now()
    db.commit()
    db.refresh(g)
    return _serialize_game(g)


def set_game_request_updates(db: Session, game_id: str, enabled: bool) -> dict | None:
    g = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == game_id).first()
    if g is None:
        return None
    g.request_updates_enabled = bool(enabled)
    g.updated_at = _now()
    db.commit()
    db.refresh(g)
    return _serialize_game(g)


def overview(db: Session) -> dict:
    counts = dict(
        db.query(NativeMenuVersion.status, func.count(NativeMenuVersion.id)).group_by(NativeMenuVersion.status).all()
    )
    games = db.query(func.count(NativeMenuGame.id)).scalar() or 0
    approved_games = (
        db.query(func.count(func.distinct(NativeMenuVersion.game_id)))
        .filter(NativeMenuVersion.status == "approved")
        .scalar()
        or 0
    )
    last_report = db.query(func.max(NativeMenuGame.last_reported_at)).scalar()
    return {
        "games": int(games),
        "games_published": int(approved_games),
        "games_pending_first": int(games) - int(approved_games),
        "pending_versions": int(counts.get("pending", 0)),
        "approved_versions": int(counts.get("approved", 0)),
        "rejected_versions": int(counts.get("rejected", 0)),
        "retired_versions": int(counts.get("retired", 0)),
        "last_reported_at": _iso(last_report),
    }


def list_versions(db: Session, game_id: str) -> list[dict]:
    rows = (
        db.query(NativeMenuVersion)
        .filter(NativeMenuVersion.game_id == game_id)
        .order_by(NativeMenuVersion.id.desc())
        .all()
    )
    out: list[dict] = []
    for v in rows:
        item = _version_summary(v)
        item["device_count"] = int(
            db.query(func.count(NativeMenuDevice.id)).filter(NativeMenuDevice.version_id == v.id).scalar() or 0
        )
        allowed_set = set(_allowed_keys(db, v))
        item["allowed_count"] = sum(
            1 for block in build_feature_blocks(_features(v))
            if block.get("member_keys") and all(k in allowed_set for k in block["member_keys"])
        )
        out.append(item)
    return out


def list_pending(db: Session, limit: int = 100) -> list[dict]:
    rows = (
        db.query(NativeMenuVersion)
        .filter(NativeMenuVersion.status == "pending")
        .order_by(NativeMenuVersion.last_reported_at.desc(), NativeMenuVersion.id.desc())
        .limit(min(max(int(limit), 1), 500))
        .all()
    )
    names = {g.game_id: g.name for g in db.query(NativeMenuGame).all()}
    out: list[dict] = []
    for v in rows:
        item = _version_summary(v)
        item["game_name"] = names.get(v.game_id, v.game_id)
        item["device_count"] = int(
            db.query(func.count(NativeMenuDevice.id)).filter(NativeMenuDevice.version_id == v.id).scalar() or 0
        )
        out.append(item)
    return out


def list_point_logs(db: Session, q: str = "", game_id: str = "", page: int = 1,
                     page_size: int = 20) -> tuple[list[dict], int]:
    """积分消耗日志（native_menu_point_logs）：按账号邮箱/UID/功能 key 搜索，按时间倒序。"""
    query = db.query(NativeMenuPointLog)
    gid = (game_id or "").strip()
    if gid:
        query = query.filter(NativeMenuPointLog.game_id == gid)
    qq = (q or "").strip()
    if qq:
        like = f"%{qq}%"
        conds = [NativeMenuPointLog.account_email.like(like), NativeMenuPointLog.feature_key.like(like)]
        if qq.isdigit():
            conds.append(NativeMenuPointLog.wp_user_id == int(qq))
        query = query.filter(or_(*conds))
    total = int(query.count() or 0)
    page = max(int(page or 1), 1)
    page_size = min(max(int(page_size or 20), 1), 100)
    rows = (
        query.order_by(NativeMenuPointLog.id.desc())
        .offset((page - 1) * page_size)
        .limit(page_size)
        .all()
    )
    game_ids = {r.game_id for r in rows}
    names: dict[str, str] = {}
    if game_ids:
        names = {
            gid_: (name or gid_)
            for gid_, name in db.query(NativeMenuGame.game_id, NativeMenuGame.name)
            .filter(NativeMenuGame.game_id.in_(game_ids)).all()
        }
    labels: dict[tuple[str, str], str] = {}
    for gid_ in game_ids:
        latest = (
            db.query(NativeMenuVersion)
            .filter(NativeMenuVersion.game_id == gid_)
            .order_by(NativeMenuVersion.id.desc())
            .first()
        )
        if latest is None:
            continue
        for f in _features(latest):
            labels[(gid_, f.get("key", ""))] = f.get("label", "")
    out: list[dict] = []
    for r in rows:
        out.append({
            "id": r.id,
            "created_at": _iso(r.created_at),
            "wp_user_id": int(r.wp_user_id or 0),
            "account_email": r.account_email or "",
            "game_id": r.game_id,
            "game_name": names.get(r.game_id, r.game_id),
            "feature_key": r.feature_key,
            "feature_label": labels.get((r.game_id, r.feature_key), ""),
            "unlock_mode": r.unlock_mode or "",
            "cost": int(r.cost or 0),
            "points_before": int(r.points_before or 0),
            "points_after": int(r.points_after or 0),
        })
    return out, total


def _validate_allowed(v: NativeMenuVersion, allowed: list[str]) -> list[str]:
    keys = {f["key"] for f in _features(v)}
    out: list[str] = []
    seen: set[str] = set()
    for raw in allowed:
        if not isinstance(raw, str):
            _fail("allowed 必须是字符串数组")
        if raw in seen:
            continue
        seen.add(raw)
        if raw not in keys:
            _fail(f"allowed 含未知功能: {raw}")
        out.append(raw)
    return out


def _apply_allowed(db: Session, v: NativeMenuVersion, allowed: list[str]) -> None:
    keys = set(_validate_allowed(v, allowed))
    rows = db.query(NativeMenuFeaturePolicy).filter(NativeMenuFeaturePolicy.version_id == v.id).all()
    have = {r.feature_key for r in rows}
    missing = [f["key"] for f in _features(v) if f["key"] not in have]
    now = _now()
    for r in rows:
        r.allowed = r.feature_key in keys
        r.updated_at = now
    for key in missing:
        db.add(NativeMenuFeaturePolicy(version_id=v.id, feature_key=key, allowed=key in keys, updated_at=now))


def set_policies(db: Session, version_id: int, allowed: list[str]) -> dict | None:
    v = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == version_id).first()
    if v is None:
        return None
    _apply_allowed(db, v, allowed)
    v.updated_at = _now()
    db.commit()
    return get_version_detail(db, version_id)


def _normalize_custom_emails(raw_emails: list[str]) -> list[dict]:
    """校验并解析定制账号邮箱：规范化/去重，并在社区库按邮箱解析 wp_user_id。"""
    if not isinstance(raw_emails, list):
        _fail("custom_emails 必须是邮箱数组")
    if len(raw_emails) > MAX_CUSTOM_EMAILS:
        _fail(f"定制账号最多 {MAX_CUSTOM_EMAILS} 个")
    seen_email: set[str] = set()
    seen_uid: set[int] = set()
    out: list[dict] = []
    for raw in raw_emails:
        if not isinstance(raw, str):
            _fail("邮箱必须是字符串")
        email = raw.strip().lower()
        if not email:
            continue
        if not _EMAIL_RE.match(email):
            _fail(f"邮箱格式无效: {raw.strip()[:64]}")
        if email in seen_email:
            continue
        seen_email.add(email)
        user = wp_auth.find_user_by_email(email)
        if user is None:
            _fail(f"未找到社区账号: {email}")
        uid = int(user["id"])
        if uid in seen_uid:
            continue
        seen_uid.add(uid)
        out.append({"wp_user_id": uid, "email": (user.get("user_email") or email).strip().lower()})
    return out


def _require_enabled_vip_level(level: int) -> int:
    lvl = int(level or 0)
    if lvl <= 0:
        _fail("请选择会员等级")
    levels = wp_auth.list_vip_levels()
    if not levels:
        _fail("社区未配置可用会员等级")
    enabled = {int(x["level"]) for x in levels if x.get("enabled")}
    if lvl not in enabled:
        _fail("会员等级不存在或未启用")
    return lvl


def set_feature_rules(db: Session, version_id: int, keys: list[str], unlock_type: str,
                      vip_level: int = 0, points_cost: int = 0, points_mode: str = "",
                      custom_emails: list[str] | None = None) -> dict | None:
    """设置功能解锁方式（单选）：free / vip / custom / points；支持单功能与整版本批量。"""
    v = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == version_id).first()
    if v is None:
        return None
    if not isinstance(keys, list) or not keys:
        _fail("请选择要配置的功能")
    feats = _features(v)
    valid_keys = {f["key"] for f in feats}
    norm_keys: list[str] = []
    seen: set[str] = set()
    for key in keys:
        if not isinstance(key, str) or key not in valid_keys:
            _fail(f"未知功能: {key}")
        if key not in seen:
            seen.add(key)
            norm_keys.append(key)
    kind = (unlock_type or "").strip().lower()
    if kind not in UNLOCK_TYPES:
        _fail("解锁方式只能是 free / vip / custom / points")
    lvl = 0
    cost = 0
    mode = ""
    if kind == UNLOCK_VIP:
        lvl = _require_enabled_vip_level(vip_level)
    elif kind == UNLOCK_POINTS:
        try:
            cost = int(points_cost)
        except (TypeError, ValueError):
            cost = 0
        if cost <= 0:
            _fail("积分数量必须大于 0")
        mode = (points_mode or "").strip().lower()
        if mode not in POINTS_MODES:
            _fail("积分模式只能是 day（24 小时）或 permanent（永久）")
    parsed_custom = None
    if kind == UNLOCK_CUSTOM and custom_emails is not None:
        parsed_custom = _normalize_custom_emails(custom_emails)

    now = _now()
    rows = _policy_rows(db, v.id)
    for f in feats:
        if f["key"] not in rows:
            row = NativeMenuFeaturePolicy(
                version_id=v.id, feature_key=f["key"], allowed=False,
                unlock_type=UNLOCK_FREE, vip_level=0, points_cost=0, points_mode="",
                updated_at=now,
            )
            db.add(row)
            rows[f["key"]] = row
    for key in norm_keys:
        row = rows[key]
        row.unlock_type = kind
        row.vip_level = lvl if kind == UNLOCK_VIP else 0
        row.points_cost = cost if kind == UNLOCK_POINTS else 0
        row.points_mode = mode if kind == UNLOCK_POINTS else ""
        row.updated_at = now
        if kind != UNLOCK_CUSTOM:
            (db.query(NativeMenuCustomAccount)
             .filter(NativeMenuCustomAccount.version_id == v.id,
                     NativeMenuCustomAccount.feature_key == key)
             .delete(synchronize_session=False))
        elif parsed_custom is not None:
            (db.query(NativeMenuCustomAccount)
             .filter(NativeMenuCustomAccount.version_id == v.id,
                     NativeMenuCustomAccount.feature_key == key)
             .delete(synchronize_session=False))
            for acc in parsed_custom:
                db.add(NativeMenuCustomAccount(
                    version_id=v.id, feature_key=key,
                    wp_user_id=int(acc["wp_user_id"]), email=acc["email"], created_at=now,
                ))
    v.updated_at = now
    db.commit()
    return get_version_detail(db, version_id)


def approve_version(db: Session, version_id: int, allowed: list[str] | None = None,
                    note: str = "", admin: str = "") -> dict | None:
    v = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == version_id).first()
    if v is None:
        return None
    if v.status == "approved":
        return get_version_detail(db, version_id)
    if v.status == "retired":
        _fail("已停用的版本请先恢复启用")
    if allowed is not None:
        _apply_allowed(db, v, allowed)
    now = _now()
    v.status = "approved"
    v.reviewed_at = now
    v.reviewed_by = admin or None
    v.review_note = (note or "")[:255]
    v.updated_at = now
    db.commit()
    return get_version_detail(db, version_id)


def reject_version(db: Session, version_id: int, note: str = "", admin: str = "") -> dict | None:
    v = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == version_id).first()
    if v is None:
        return None
    if v.status != "pending":
        _fail("只有待审核的版本可以拒绝")
    now = _now()
    v.status = "rejected"
    v.reviewed_at = now
    v.reviewed_by = admin or None
    v.review_note = (note or "")[:255]
    v.updated_at = now
    db.commit()
    return get_version_detail(db, version_id)


def retire_version(db: Session, version_id: int, note: str = "", admin: str = "") -> dict | None:
    v = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == version_id).first()
    if v is None:
        return None
    if v.status != "approved":
        _fail("只有已发布的版本可以停用")
    now = _now()
    v.status = "retired"
    v.reviewed_at = now
    v.reviewed_by = admin or None
    v.review_note = (note or "")[:255]
    v.updated_at = now
    db.commit()
    return get_version_detail(db, version_id)


def restore_version(db: Session, version_id: int, admin: str = "") -> dict | None:
    v = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == version_id).first()
    if v is None:
        return None
    if v.status != "retired":
        _fail("只有已停用的版本可以恢复启用")
    now = _now()
    v.status = "approved"
    v.reviewed_at = now
    v.reviewed_by = admin or None
    v.updated_at = now
    db.commit()
    return get_version_detail(db, version_id)



_STATS_TZ = timezone(timedelta(hours=8))


def _valid_account_session(db: Session, token: str | None, game_id: str, device_id: str):
    """只认有效、未撤销、同游戏同设备的社区账号会话；卡密态不参与新菜单统计。"""
    token = (token or "").strip()
    if not token:
        return None
    session = db.query(SessionToken).filter(SessionToken.token == token).first()
    if session is None or session.revoked:
        return None
    if session.game_id != game_id or session.device_id != device_id:
        return None
    if not session.wp_user_id:
        return None
    expires = session.expires_at
    if expires is None:
        return None
    if expires.tzinfo is None:
        expires = expires.replace(tzinfo=timezone.utc)
    if expires <= utcnow():
        return None
    return session


def _utc(value: datetime) -> datetime:
    return value if value.tzinfo is not None else value.replace(tzinfo=timezone.utc)


def account_access(db: Session, game_id: str, fingerprint: str, device_id: str,
                   token: str) -> dict:
    """按登录账号返回功能解锁状态：VIP 等级、定制命中、积分是否已解锁（永久或未到期），以及实时积分。"""
    session = _valid_account_session(db, token, game_id, device_id)
    if session is None:
        raise NativeMenuAuthError("登录已失效，请重新登录")
    wp_user_id = int(session.wp_user_id)
    user = wp_auth.find_wp_user_by_id(wp_user_id)
    if user is None:
        raise NativeMenuAuthError("账号不存在或已失效")
    email = (user.get("user_email") or "").strip().lower()
    vip = wp_auth.get_vip_info(wp_user_id)
    profile = wp_auth.get_account_profile(wp_user_id, email)
    now = _now()
    features_out: dict[str, dict] = {}
    v = (
        db.query(NativeMenuVersion)
        .filter(NativeMenuVersion.game_id == game_id, NativeMenuVersion.fingerprint == fingerprint)
        .first()
    )
    if v is not None and v.status == "approved":
        rows = _policy_rows(db, v.id)
        custom_map: dict[str, set[int]] = {}
        for c in db.query(NativeMenuCustomAccount).filter(
                NativeMenuCustomAccount.version_id == v.id).all():
            custom_map.setdefault(c.feature_key, set()).add(int(c.wp_user_id))
        unlock_map = {
            u.feature_key: u
            for u in db.query(NativeMenuPointUnlock).filter(
                NativeMenuPointUnlock.wp_user_id == wp_user_id,
                NativeMenuPointUnlock.game_id == game_id,
            ).all()
        }
        vip_level = int(vip.get("vip_level") or 0)
        for f in _features(v):
            key = f.get("key", "")
            rule = _policy_rule(rows.get(key))
            if rule["type"] == UNLOCK_FREE:
                continue
            ok = False
            expires_at = None
            if rule["type"] == UNLOCK_VIP:
                need = int(rule.get("vip_level") or 0)
                ok = need > 0 and vip_level >= need
            elif rule["type"] == UNLOCK_CUSTOM:
                ok = wp_user_id in custom_map.get(key, set())
            elif rule["type"] == UNLOCK_POINTS:
                # 积分解锁：VIP 会员免费使用；普通用户需积分已解锁（永久或未到期）
                if vip_level >= 1:
                    ok = True
                else:
                    u = unlock_map.get(key)
                    if u is not None:
                        if (u.unlock_mode or "").strip().lower() == POINTS_MODE_PERMANENT:
                            ok = True
                        elif u.expires_at is not None and _utc(u.expires_at) > now:
                            ok = True
                            expires_at = _iso(_utc(u.expires_at))
            features_out[key] = {"ok": bool(ok), "expires_at": expires_at}
    return {
        "game_id": game_id,
        "fingerprint": fingerprint,
        "points": int(profile.get("points") or 0),
        "vip_level": int(vip.get("vip_level") or 0),
        "vip_name": vip.get("vip_name") or "",
        "features": features_out,
    }


def points_unlock(db: Session, game_id: str, fingerprint: str, device_id: str,
                  token: str, feature_key: str) -> dict:
    """积分解锁：服务端扣真实社区积分（wp_usermeta.points）+ 本地扣减日志 + 解锁记录（24 小时/永久）。"""
    with _points_lock:
        session = _valid_account_session(db, token, game_id, device_id)
        if session is None:
            raise NativeMenuAuthError("登录已失效，请重新登录")
        wp_user_id = int(session.wp_user_id)
        v = (
            db.query(NativeMenuVersion)
            .filter(NativeMenuVersion.game_id == game_id, NativeMenuVersion.fingerprint == fingerprint)
            .first()
        )
        if v is None:
            _fail("清单版本不存在")
        if v.status != "approved":
            _fail("该版本尚未发布，暂不能解锁")
        key = (feature_key or "").strip()
        if key not in {f["key"] for f in _features(v)}:
            _fail("功能不存在")
        rows = _policy_rows(db, v.id)
        row = rows.get(key)
        if row is None or not bool(row.allowed):
            _fail("该功能未放行")
        rule = _policy_rule(row)
        if rule["type"] != UNLOCK_POINTS:
            _fail("该功能不是积分解锁")
        cost = int(rule.get("points_cost") or 0)
        mode = (rule.get("points_mode") or "").strip().lower()
        if cost <= 0 or mode not in POINTS_MODES:
            _fail("积分解锁配置无效")
        # VIP 会员免费使用积分解锁功能：不扣积分、不写扣减日志/解锁记录
        vip = wp_auth.get_vip_info(wp_user_id)
        if int(vip.get("vip_level") or 0) >= 1:
            return {
                "feature_key": key,
                "unlock_mode": mode,
                "cost": 0,
                "expires_at": None,
                "already_unlocked": True,
                "access": account_access(db, game_id, fingerprint, device_id, token),
            }
        now = _now()
        existing = (
            db.query(NativeMenuPointUnlock)
            .filter(
                NativeMenuPointUnlock.wp_user_id == wp_user_id,
                NativeMenuPointUnlock.game_id == game_id,
                NativeMenuPointUnlock.feature_key == key,
            )
            .first()
        )
        if existing is not None:
            active = False
            exp_iso = None
            if (existing.unlock_mode or "").strip().lower() == POINTS_MODE_PERMANENT:
                active = True
            elif existing.expires_at is not None and _utc(existing.expires_at) > now:
                active = True
                exp_iso = _iso(_utc(existing.expires_at))
            if active:
                return {
                    "feature_key": key,
                    "unlock_mode": existing.unlock_mode or mode,
                    "cost": 0,
                    "expires_at": exp_iso,
                    "already_unlocked": True,
                    "access": account_access(db, game_id, fingerprint, device_id, token),
                }
        user = wp_auth.find_wp_user_by_id(wp_user_id)
        if user is None:
            raise NativeMenuAuthError("账号不存在或已失效")
        email = (user.get("user_email") or "").strip().lower()
        deducted = wp_points.deduct_points(wp_user_id, cost)
        expires = now + timedelta(hours=DAY_UNLOCK_HOURS) if mode == POINTS_MODE_DAY else None
        try:
            if existing is None:
                existing = NativeMenuPointUnlock(
                    wp_user_id=wp_user_id, game_id=game_id, feature_key=key, created_at=now,
                )
                db.add(existing)
            existing.unlock_mode = mode
            existing.cost = cost
            existing.expires_at = expires
            existing.updated_at = now
            db.add(NativeMenuPointLog(
                wp_user_id=wp_user_id,
                account_email=email,
                game_id=game_id,
                feature_key=key,
                unlock_mode=mode,
                cost=cost,
                points_before=int(deducted.get("before") or 0),
                points_after=int(deducted.get("after") or 0),
                created_at=now,
            ))
            db.commit()
        except Exception:
            db.rollback()
            try:
                wp_points.refund_points(wp_user_id, cost)
            except Exception:  # noqa: BLE001
                log.exception("积分解锁本地落库失败且社区积分补偿失败 user=%s feature=%s cost=%s",
                              wp_user_id, key, cost)
            raise
        return {
            "feature_key": key,
            "unlock_mode": mode,
            "cost": cost,
            "expires_at": _iso(expires),
            "already_unlocked": False,
            "access": account_access(db, game_id, fingerprint, device_id, token),
        }


def record_presence(db: Session, game_id: str, device_id: str, token: str | None = None,
                    app_version_name: str = "", app_version_code: int = 0,
                    manifest_fingerprint: str = "") -> dict:
    """新 mod 菜单在线/活跃上报：只记游客或账号两态，不碰旧 online_presence。"""
    gid = _text(game_id, "game_id", max_len=64, required=True).strip()
    dev = _text(device_id, "device_id", max_len=128, required=True).strip()
    if not is_valid_device_id(dev):
        _fail("device_id 形态无效")
    game = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == gid).first()
    if game is None:
        return {"counted": False, "identity": "guest"}
    now = _now()
    session = _valid_account_session(db, token, gid, dev)
    identity = "account" if session is not None else "guest"
    wp_user_id = int(session.wp_user_id) if session is not None else None
    day = now.astimezone(_STATS_TZ).date().isoformat()

    p = (db.query(NativeMenuPresence)
         .filter(NativeMenuPresence.game_id == gid, NativeMenuPresence.device_id == dev).first())
    if p is None:
        p = NativeMenuPresence(game_id=gid, device_id=dev, first_seen_at=now, report_count=0)
        db.add(p)
    p.identity = identity
    p.wp_user_id = wp_user_id
    p.last_seen_at = now
    p.report_count = (p.report_count or 0) + 1
    if manifest_fingerprint:
        p.last_manifest_fingerprint = manifest_fingerprint[:64]
    if app_version_name:
        p.last_app_version = app_version_name[:64]
    if app_version_code:
        p.last_app_version_code = int(app_version_code)

    d = (db.query(NativeMenuDaily)
         .filter(NativeMenuDaily.stat_day == day, NativeMenuDaily.game_id == gid,
                 NativeMenuDaily.device_id == dev).first())
    if d is None:
        d = NativeMenuDaily(stat_day=day, game_id=gid, device_id=dev, first_seen_at=now,
                            report_count=0)
        db.add(d)
    d.identity = identity
    d.wp_user_id = wp_user_id
    d.last_seen_at = now
    d.report_count = (d.report_count or 0) + 1
    db.commit()
    return {"counted": True, "identity": identity, "stat_day": day}


def _device_sets(rows):
    """rows: (game_id, device_id, identity) -> overall sets + per-game sets."""
    all_devices: set[str] = set()
    account_devices: set[str] = set()
    per: dict[str, tuple[set[str], set[str]]] = {}
    for gid, dev, ident in rows:
        all_devices.add(dev)
        bucket = per.setdefault(gid, (set(), set()))
        bucket[0].add(dev)
        if ident == "account":
            account_devices.add(dev)
            bucket[1].add(dev)
    return all_devices, account_devices, per


def native_menu_dashboard(db: Session) -> dict:
    """新 mod 菜单看板：只有游客/账号两类，不使用旧 online_presence/feature_flags。"""
    now = utcnow()
    window = int(get_settings().online_window_seconds or 90)
    cut = now - timedelta(seconds=window)
    online_rows = (
        db.query(NativeMenuPresence.game_id, NativeMenuPresence.device_id, NativeMenuPresence.identity)
        .filter(NativeMenuPresence.last_seen_at >= cut)
        .all()
    )
    o_all, o_acc, o_per = _device_sets(online_rows)

    today = now.astimezone(_STATS_TZ).date()
    today_s = today.isoformat()
    d7_s = (today - timedelta(days=6)).isoformat()
    d30_s = (today - timedelta(days=29)).isoformat()
    daily_rows = db.query(
        NativeMenuDaily.stat_day, NativeMenuDaily.game_id,
        NativeMenuDaily.device_id, NativeMenuDaily.identity,
    ).all()
    today_rows = [(g, d, i) for day, g, d, i in daily_rows if day == today_s]
    d7_rows = [(g, d, i) for day, g, d, i in daily_rows if day >= d7_s]
    d30_rows = [(g, d, i) for day, g, d, i in daily_rows if day >= d30_s]
    all_rows = [(g, d, i) for _, g, d, i in daily_rows]
    t_all, t_acc, t_per = _device_sets(today_rows)
    w7_all, w7_acc, w7_per = _device_sets(d7_rows)
    w30_all, w30_acc, w30_per = _device_sets(d30_rows)
    a_all, a_acc, a_per = _device_sets(all_rows)

    def _row(gid: str, name: str) -> dict:
        def _v(sets, idx):
            bucket = sets.get(gid)
            if bucket is None:
                return 0
            return len(bucket[idx]) if idx == 1 else len(bucket[0] - bucket[1]) if idx == 2 else len(bucket[0])
        return {
            "game_id": gid, "name": name,
            "online": _v(o_per, 0), "online_account": _v(o_per, 1), "online_guest": _v(o_per, 2),
            "today_active": _v(t_per, 0), "today_account": _v(t_per, 1), "today_guest": _v(t_per, 2),
            "d7_active": _v(w7_per, 0), "d7_account": _v(w7_per, 1), "d7_guest": _v(w7_per, 2),
            "d30_active": _v(w30_per, 0), "d30_account": _v(w30_per, 1), "d30_guest": _v(w30_per, 2),
            "all_active": _v(a_per, 0), "all_account": _v(a_per, 1), "all_guest": _v(a_per, 2),
        }

    games = db.query(NativeMenuGame).all()
    by_game = [_row(g.game_id, g.name or g.game_id) for g in games]
    by_game.sort(key=lambda r: (-r["all_active"], -r["d30_active"], -r["d7_active"], -r["online"], r["game_id"]))
    last = db.query(func.max(NativeMenuPresence.last_seen_at)).scalar()
    return {
        "online_window_seconds": window,
        "total_online": len(o_all),
        "online_account": len(o_acc),
        "online_guest": len(o_all - o_acc),
        "today_active_devices": len(t_all),
        "today_account_devices": len(t_acc),
        "today_guest_devices": len(t_all - t_acc),
        "d7_active_devices": len(w7_all),
        "d7_account_devices": len(w7_acc),
        "d7_guest_devices": len(w7_all - w7_acc),
        "d30_active_devices": len(w30_all),
        "d30_account_devices": len(w30_acc),
        "d30_guest_devices": len(w30_all - w30_acc),
        "all_active_devices": len(a_all),
        "all_account_devices": len(a_acc),
        "all_guest_devices": len(a_all - a_acc),
        "online_by_game": by_game,
        "last_presence_at": _iso(last),
        "data_note": "新 mod 菜单独立口径：只有游客/账号；在线=近 online_window_seconds 内有 presence 上报；活跃=北京时间自然日日报表按设备去重。",
    }


# ---- 设备日志（新）：新 mod 菜单设备列表 / 详情（2026-12-18） ----

def _presence_device_dict(r: NativeMenuPresence, names: dict[str, str],
                          accounts: dict[int, dict], now: datetime, window: int) -> dict:
    """native_menu_presence 一行（game_id+device_id）→ 设备日志列表行。"""
    last = r.last_seen_at
    if last is not None and last.tzinfo is None:
        last = last.replace(tzinfo=timezone.utc)
    online = bool(last is not None and (now - last).total_seconds() <= window)
    acct = accounts.get(int(r.wp_user_id)) if r.wp_user_id else None
    return {
        "game_id": r.game_id,
        "game_name": names.get(r.game_id, r.game_id),
        "device_id": mask_device_id(r.device_id),
        "device_id_full": r.device_id,
        "identity": r.identity or "guest",
        "wp_user_id": r.wp_user_id,
        "account_email": (acct or {}).get("user_email"),
        "account_username": (acct or {}).get("user_login"),
        "online": online,
        "first_seen_at": _iso(r.first_seen_at),
        "last_seen_at": _iso(r.last_seen_at),
        "report_count": int(r.report_count or 0),
        "last_app_version": r.last_app_version or "",
        "last_app_version_code": int(r.last_app_version_code or 0),
        "last_manifest_fingerprint": r.last_manifest_fingerprint or "",
    }


def list_device_log(db: Session, *, device_id: str | None = None, game_id: str | None = None,
                    identity: str | None = None, wp_user_id: int | None = None,
                    from_dt: datetime | None = None, to_dt: datetime | None = None,
                    page: int = 1, page_size: int = 20) -> tuple[list[dict], int]:
    """设备日志（新）列表：native_menu_presence 按 game_id+device_id 去重快照。"""
    q = db.query(NativeMenuPresence)
    if device_id and device_id.strip():
        q = q.filter(NativeMenuPresence.device_id == device_id.strip())
    if game_id and game_id.strip():
        q = q.filter(NativeMenuPresence.game_id == game_id.strip())
    if identity and identity.strip():
        q = q.filter(NativeMenuPresence.identity == identity.strip())
    if wp_user_id is not None:
        q = q.filter(NativeMenuPresence.wp_user_id == int(wp_user_id))
    if from_dt is not None:
        q = q.filter(NativeMenuPresence.last_seen_at >= from_dt)
    if to_dt is not None:
        q = q.filter(NativeMenuPresence.last_seen_at <= to_dt)

    total = q.count()
    page = max(int(page or 1), 1)
    page_size = min(max(int(page_size or 20), 1), 200)
    rows = (q.order_by(NativeMenuPresence.last_seen_at.desc(), NativeMenuPresence.id.desc())
             .offset((page - 1) * page_size).limit(page_size).all())
    names = {g.game_id: (g.name or g.game_id) for g in db.query(NativeMenuGame).all()}
    wp_ids = {int(r.wp_user_id) for r in rows if r.wp_user_id}
    accounts: dict[int, dict] = {}
    if wp_ids:
        try:
            accounts = wp_auth.find_wp_users_by_ids(wp_ids)
        except wp_auth.WpLookupError:
            accounts = {}
    now = utcnow()
    window = int(get_settings().online_window_seconds or 90)
    return [_presence_device_dict(r, names, accounts, now, window) for r in rows], total


def device_log_detail(db: Session, device_id: str) -> dict | None:
    """设备日志（新）单设备详情：当前状态 + 按日活跃 + 上报过的清单版本。"""
    did = (device_id or "").strip()
    if not did:
        return None
    pres = (db.query(NativeMenuPresence).filter(NativeMenuPresence.device_id == did)
            .order_by(NativeMenuPresence.last_seen_at.desc(), NativeMenuPresence.id.desc()).all())
    dev_rows = (db.query(NativeMenuDevice).filter(NativeMenuDevice.device_id == did)
                .order_by(NativeMenuDevice.last_reported_at.desc(), NativeMenuDevice.id.desc()).all())
    if not pres and not dev_rows:
        return None

    names = {g.game_id: (g.name or g.game_id) for g in db.query(NativeMenuGame).all()}
    wp_ids = {int(r.wp_user_id) for r in pres if r.wp_user_id}
    accounts: dict[int, dict] = {}
    if wp_ids:
        try:
            accounts = wp_auth.find_wp_users_by_ids(wp_ids)
        except wp_auth.WpLookupError:
            accounts = {}
    now = utcnow()
    window = int(get_settings().online_window_seconds or 90)

    daily_rows = (db.query(NativeMenuDaily).filter(NativeMenuDaily.device_id == did)
                  .order_by(NativeMenuDaily.stat_day.desc(), NativeMenuDaily.id.desc()).limit(200).all())
    version_ids = {int(d.version_id) for d in dev_rows}
    vmap = {}
    if version_ids:
        vmap = {v.id: v for v in db.query(NativeMenuVersion).filter(NativeMenuVersion.id.in_(version_ids)).all()}
    versions = []
    for d in dev_rows:
        v = vmap.get(d.version_id)
        if v is None:
            continue
        item = _version_summary(v)
        item["game_name"] = names.get(v.game_id, v.game_id)
        item["device_report_count"] = int(d.report_count or 0)
        item["device_first_reported_at"] = _iso(d.first_reported_at)
        item["device_last_reported_at"] = _iso(d.last_reported_at)
        versions.append(item)

    return {
        "device_id": mask_device_id(did),
        "device_id_full": did,
        "online_window_seconds": window,
        "presence": [_presence_device_dict(r, names, accounts, now, window) for r in pres],
        "daily": [
            {
                "stat_day": d.stat_day, "game_id": d.game_id,
                "game_name": names.get(d.game_id, d.game_id),
                "identity": d.identity or "guest", "wp_user_id": d.wp_user_id,
                "first_seen_at": _iso(d.first_seen_at), "last_seen_at": _iso(d.last_seen_at),
                "report_count": int(d.report_count or 0),
            }
            for d in daily_rows
        ],
        "versions": versions,
    }


############################ 远程公告（新） ############################

def native_announcement_dict(a: NativeMenuAnnouncement) -> dict:
    """后台/客户端共用的公告字段（时间统一 ISO；客户端只取需要的字段）。"""
    return {
        "id": a.id,
        "scope": a.scope,
        "game_id": a.game_id,
        "title": a.title,
        "content": a.content,
        "enabled": bool(a.enabled),
        "sort_order": int(a.sort_order or 0),
        "popup_mode": a.popup_mode or "every_open",
        "start_at": _iso(a.start_at),
        "end_at": _iso(a.end_at),
        "countdown_seconds": int(a.countdown_seconds or 0),
        "created_at": _iso(a.created_at),
        "updated_at": _iso(a.updated_at),
    }


def active_native_announcements(db: Session, game_id: str) -> list[dict]:
    """按服务器当前时刻筛出生效公告：启用 + 范围命中 + 时间窗内；按 sort_order 升序。"""
    now = _now()
    rows = (
        db.query(NativeMenuAnnouncement)
        .filter(
            NativeMenuAnnouncement.enabled.is_(True),
            or_(
                NativeMenuAnnouncement.scope == "global",
                and_(NativeMenuAnnouncement.scope == "game", NativeMenuAnnouncement.game_id == game_id),
            ),
        )
        .order_by(NativeMenuAnnouncement.sort_order.asc(), NativeMenuAnnouncement.id.asc())
        .all()
    )
    out = []
    for a in rows:
        if a.start_at is not None and now < _utc(a.start_at):
            continue
        if a.end_at is not None and now > _utc(a.end_at):
            continue
        out.append({
            "id": a.id,
            "title": a.title,
            "content": a.content,
            "popup_mode": a.popup_mode or "every_open",
            "countdown_seconds": int(a.countdown_seconds or 0),
            "sort_order": int(a.sort_order or 0),
        })
    return out
