from __future__ import annotations

from datetime import datetime
from typing import Any, Optional

from pydantic import BaseModel, Field


class NativeMenuReportRequest(BaseModel):
    """客户端上报一份原生菜单清单快照（内容按规范化后的指纹去重）。"""

    game_id: str = Field(default="", max_length=64)
    device_id: str = Field(min_length=4, max_length=128)
    app_version_name: str = Field(default="", max_length=64)
    app_version_code: int = Field(default=0, ge=0)
    manifest: dict[str, Any]


class NativeMenuDecisionRequest(BaseModel):
    note: str = Field(default="", max_length=255)
    allowed: Optional[list[str]] = None


class NativeMenuPolicyRequest(BaseModel):
    allowed: list[str] = Field(default_factory=list)


class NativeMenuGameStatusRequest(BaseModel):
    """「游戏状态」总开关：true=开启游戏，false=停止游戏。"""

    enabled: bool


class NativeMenuGameAuthModeRequest(BaseModel):
    """登录模式（新菜单两态）：off=免登录（不强制登录，仍可自愿登录），account=账号登录（未登录锁功能）。"""

    auth_mode: str = Field(min_length=1, max_length=16)


class NativeMenuGameUpdateRequest(BaseModel):
    """编辑游戏（新）：基础信息 / 下载渠道 / 游戏渠道 / 请求更新。"""

    name: Optional[str] = Field(default=None, max_length=128)
    auth_mode: Optional[str] = Field(default=None, max_length=16)
    enabled: Optional[bool] = None
    download_url: Optional[str] = Field(default=None, max_length=2048)
    channels: Optional[list[str]] = None
    request_updates_enabled: Optional[bool] = None


class NativeMenuGameRequestUpdatesRequest(BaseModel):
    """游戏列表（新）的「请求更新」接收开关。"""

    enabled: bool


class NativeMenuAnnouncementCreate(BaseModel):
    """后台「远程公告（新）」：只给新 mod 菜单使用。"""

    scope: str = Field(default="global", pattern="^(global|game)$")
    game_id: Optional[str] = Field(default=None, max_length=64)
    title: str = Field(min_length=1, max_length=128)
    content: str = Field(min_length=1, max_length=4000)
    enabled: bool = True
    sort_order: int = 0
    popup_mode: str = Field(default="every_open", pattern="^(every_open|once_device)$")
    start_at: Optional[datetime] = None
    end_at: Optional[datetime] = None
    countdown_seconds: int = Field(default=0, ge=0, le=86400)


class NativeMenuAnnouncementUpdate(BaseModel):
    scope: Optional[str] = Field(default=None, pattern="^(global|game)$")
    game_id: Optional[str] = Field(default=None, max_length=64)
    title: Optional[str] = Field(default=None, min_length=1, max_length=128)
    content: Optional[str] = Field(default=None, min_length=1, max_length=4000)
    enabled: Optional[bool] = None
    sort_order: Optional[int] = None
    popup_mode: Optional[str] = Field(default=None, pattern="^(every_open|once_device)$")
    start_at: Optional[datetime] = None
    end_at: Optional[datetime] = None
    countdown_seconds: Optional[int] = Field(default=None, ge=0, le=86400)


class NativeMenuRuleRequest(BaseModel):
    """功能解锁配置（单选）：keys 为要设置的功能 item key；custom_emails 仅 custom 使用（None=保留原绑定）。"""

    keys: list[str] = Field(min_length=1)
    unlock_type: str = Field(min_length=1, max_length=16)
    vip_level: int = 0
    points_cost: int = 0
    points_mode: str = Field(default="", max_length=16)
    custom_emails: Optional[list[str]] = None


class NativeMenuAccountAccessRequest(BaseModel):
    """账号维度的功能可用性查询 / 积分解锁（会话 token 必须有效、未撤销、同游戏同设备）。"""

    game_id: str = Field(min_length=1, max_length=64)
    fingerprint: str = Field(min_length=1, max_length=64)
    device_id: str = Field(min_length=4, max_length=128)
    token: str = Field(min_length=1, max_length=256)


class NativeMenuPointsUnlockRequest(NativeMenuAccountAccessRequest):
    feature_key: str = Field(min_length=1, max_length=128)


class TermsConfigRequest(BaseModel):
    """后台设置：客户端「使用条款」弹窗文案与联系邮箱。"""

    title: str = Field(default="", max_length=120)
    subtitle: str = Field(default="", max_length=240)
    highlight: str = Field(default="", max_length=240)
    lines: list[str] = Field(default_factory=list)
    email: str = Field(default="", max_length=160)


class NativeMenuPresenceRequest(BaseModel):
    """新 mod 菜单在线/活跃上报（只做游客与账号两态，无卡密）。"""

    game_id: str = Field(min_length=1, max_length=64)
    device_id: str = Field(min_length=4, max_length=128)
    token: str | None = Field(default=None, max_length=256)
    app_version_name: str = Field(default="", max_length=64)
    app_version_code: int = Field(default=0, ge=0)
    manifest_fingerprint: str = Field(default="", max_length=64)


class GuardChallengeRequest(BaseModel):
    core_build_id: str = Field(min_length=1, max_length=128)
    device_id: str = Field(min_length=4, max_length=128)
    install_id: str = Field(min_length=4, max_length=128)
    client_nonce: str = Field(default="", max_length=128)
    host_cert_sha256: str = Field(default="", max_length=64)


class GuardSessionRequest(BaseModel):
    core_build_id: str = Field(min_length=1, max_length=128)
    device_id: str = Field(min_length=4, max_length=128)
    install_id: str = Field(min_length=4, max_length=128)
    challenge: str = Field(min_length=1, max_length=128)
    server_nonce: str = Field(min_length=1, max_length=128)
    proof: str = Field(min_length=1, max_length=256)
    host_cert_sha256: str = Field(default="", max_length=64)


class GuardBuildRegisterRequest(BaseModel):
    core_build_id: str = Field(min_length=1, max_length=128)
    core_version: str = Field(default="", max_length=64)
    manifest: dict
    signature: str = Field(default="", max_length=256)
    core_hash: str = Field(default="", max_length=128)
    verify_key: str = Field(min_length=64, max_length=64)
    watermark: str = Field(default="", max_length=128)
    games: list[str] = Field(default_factory=list)


class GuardCoreStatusRequest(BaseModel):
    status: str = Field(min_length=1, max_length=16)


class GuardSettingsRequest(BaseModel):
    mode: Optional[str] = Field(default=None, max_length=16)
    min_core_version: Optional[str] = Field(default=None, max_length=64)
