from __future__ import annotations

from datetime import datetime
from typing import Optional

from sqlalchemy import Boolean, DateTime, Integer, String, Text, UniqueConstraint, func, text
from sqlalchemy.dialects.mysql import LONGTEXT
from sqlalchemy.orm import Mapped, mapped_column

from .database import Base


class NativeMenuGame(Base):
    """原生菜单审核的独立游戏列表（与旧 games 表无关）。"""

    __tablename__ = "native_menu_games"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    game_id: Mapped[str] = mapped_column(String(64), unique=True, index=True, nullable=False)
    name: Mapped[str] = mapped_column(String(128), default="", nullable=False)
    # 游戏状态总开关：停止后该游戏全部版本、全部功能不可用。
    enabled: Mapped[bool] = mapped_column(Boolean, default=True, nullable=False)
    # 登录模式（新菜单两态，无卡密）：off=免登录（默认）/ account=账号登录（客户端须登录账号才能用功能）。
    # 2026-12-19 起 auth_mode 只控「功能是否要求登录」，不关闭账号身份能力（登录/注册/心跳看 enabled）。
    auth_mode: Mapped[str] = mapped_column(String(16), default="off", server_default="off", nullable=False)
    # 下载渠道：JSON 数组 [{name,url}]（最多 3 个，兼容旧纯 URL 字符串）
    download_url: Mapped[Optional[str]] = mapped_column(String(2048), nullable=True)
    # 游戏渠道：JSON 字符串数组（最多 12 个）
    channels_json: Mapped[Optional[str]] = mapped_column(Text, nullable=True)
    # 「请求更新」页是否展示/接收该游戏（后续与社区重新对接）
    request_updates_enabled: Mapped[bool] = mapped_column(Boolean, default=True, server_default=text("1"), nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    updated_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    last_reported_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)


class NativeMenuVersion(Base):
    """一次客户端上报产生的不可变清单快照，审核状态单独存放。"""

    __tablename__ = "native_menu_versions"
    __table_args__ = (UniqueConstraint("game_id", "fingerprint", name="uq_native_menu_version"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    game_id: Mapped[str] = mapped_column(String(64), index=True, nullable=False)
    fingerprint: Mapped[str] = mapped_column(String(64), nullable=False)
    version_label: Mapped[str] = mapped_column(String(128), default="", nullable=False)
    app_version_name: Mapped[str] = mapped_column(String(64), default="", nullable=False)
    app_version_code: Mapped[int] = mapped_column(Integer, default=0, nullable=False)
    manifest_json: Mapped[str] = mapped_column(Text().with_variant(LONGTEXT(), "mysql"), nullable=False)
    features_json: Mapped[str] = mapped_column(Text().with_variant(LONGTEXT(), "mysql"), nullable=False)
    feature_count: Mapped[int] = mapped_column(Integer, default=0, nullable=False)
    status: Mapped[str] = mapped_column(String(16), default="pending", index=True, nullable=False)
    review_note: Mapped[str] = mapped_column(String(255), default="", nullable=False)
    reviewed_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    reviewed_by: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    updated_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    first_reported_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    last_reported_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    report_count: Mapped[int] = mapped_column(Integer, default=0, nullable=False)


class NativeMenuDevice(Base):
    """某份清单版本的上报设备（去重后只留最近上报时间与次数）。"""

    __tablename__ = "native_menu_devices"
    __table_args__ = (UniqueConstraint("version_id", "device_id", name="uq_native_menu_device"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    version_id: Mapped[int] = mapped_column(Integer, index=True, nullable=False)
    device_id: Mapped[str] = mapped_column(String(128), nullable=False)
    first_reported_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    last_reported_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    report_count: Mapped[int] = mapped_column(Integer, default=0, nullable=False)


class NativeMenuFeaturePolicy(Base):
    """按清单版本、按功能 key 的放行开关（与审核状态分开）。"""

    __tablename__ = "native_menu_feature_policies"
    __table_args__ = (UniqueConstraint("version_id", "feature_key", name="uq_native_menu_policy"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    version_id: Mapped[int] = mapped_column(Integer, index=True, nullable=False)
    feature_key: Mapped[str] = mapped_column(String(128), nullable=False)
    allowed: Mapped[bool] = mapped_column(Boolean, default=False, nullable=False)
    # 解锁方式单选：free 免费 / vip 会员专属 / custom 定制专属 / points 积分解锁。
    unlock_type: Mapped[str] = mapped_column(String(16), default="free", server_default="free", nullable=False)
    # vip：需要达到的会员等级（>= 该等级）；points：单次积分数与模式（day=24 小时 / permanent=永久）。
    vip_level: Mapped[int] = mapped_column(Integer, default=0, server_default="0", nullable=False)
    points_cost: Mapped[int] = mapped_column(Integer, default=0, server_default="0", nullable=False)
    points_mode: Mapped[str] = mapped_column(String(16), default="", server_default="", nullable=False)
    updated_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)


class NativeMenuCustomAccount(Base):
    """定制专属账号绑定：按社区邮箱解析出的 wp_user_id，挂在 版本 + 功能 上。"""

    __tablename__ = "native_menu_custom_accounts"
    __table_args__ = (UniqueConstraint("version_id", "feature_key", "wp_user_id", name="uq_native_menu_custom_account"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    version_id: Mapped[int] = mapped_column(Integer, index=True, nullable=False)
    feature_key: Mapped[str] = mapped_column(String(128), nullable=False)
    wp_user_id: Mapped[int] = mapped_column(Integer, index=True, nullable=False)
    email: Mapped[str] = mapped_column(String(190), default="", nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class NativeMenuPointUnlock(Base):
    """积分解锁记录：账号 + 游戏 + 功能唯一；day 记录 24 小时到期时间，permanent 到期为空。"""

    __tablename__ = "native_menu_point_unlocks"
    __table_args__ = (UniqueConstraint("wp_user_id", "game_id", "feature_key", name="uq_native_menu_point_unlock"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    wp_user_id: Mapped[int] = mapped_column(Integer, index=True, nullable=False)
    game_id: Mapped[str] = mapped_column(String(64), index=True, nullable=False)
    feature_key: Mapped[str] = mapped_column(String(128), nullable=False)
    unlock_mode: Mapped[str] = mapped_column(String(16), default="day", nullable=False)
    cost: Mapped[int] = mapped_column(Integer, default=0, nullable=False)
    expires_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    updated_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)


class NativeMenuPointLog(Base):
    """星光后台本地积分扣减日志：与 wp_usermeta.points 的真实扣减一一对应。"""

    __tablename__ = "native_menu_point_logs"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    wp_user_id: Mapped[int] = mapped_column(Integer, index=True, nullable=False)
    account_email: Mapped[str] = mapped_column(String(190), default="", nullable=False)
    game_id: Mapped[str] = mapped_column(String(64), index=True, nullable=False)
    feature_key: Mapped[str] = mapped_column(String(128), nullable=False)
    unlock_mode: Mapped[str] = mapped_column(String(16), default="", nullable=False)
    cost: Mapped[int] = mapped_column(Integer, default=0, nullable=False)
    points_before: Mapped[int] = mapped_column(Integer, default=0, nullable=False)
    points_after: Mapped[int] = mapped_column(Integer, default=0, nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class NativeMenuPresence(Base):
    """新 mod 菜单的当前在线快照（每个 游戏+设备 一行，仅游客/账号两态）。"""

    __tablename__ = "native_menu_presence"
    __table_args__ = (UniqueConstraint("game_id", "device_id", name="uq_native_menu_presence"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    game_id: Mapped[str] = mapped_column(String(64), index=True, nullable=False)
    device_id: Mapped[str] = mapped_column(String(128), nullable=False)
    identity: Mapped[str] = mapped_column(String(16), default="guest", nullable=False)
    wp_user_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True, index=True)
    first_seen_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    last_seen_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True, index=True)
    report_count: Mapped[int] = mapped_column(Integer, default=0, nullable=False)
    last_manifest_fingerprint: Mapped[str] = mapped_column(String(64), default="", nullable=False)
    last_app_version: Mapped[str] = mapped_column(String(64), default="", nullable=False)
    last_app_version_code: Mapped[int] = mapped_column(Integer, default=0, nullable=False)


class NativeMenuAnnouncement(Base):
    """新 mod 菜单远程公告（「远程公告（新）」Tab 专属，与旧 announcements 表完全隔离）。

    客户端只在进程首次同意使用条款后展示；countdown_seconds=0 时显示「我知道了」按钮，
    >0 时按秒倒计时归零自动关闭蒙版。开始/结束时间按服务器 UTC 时刻判断。
    """

    __tablename__ = "native_menu_announcements"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    scope: Mapped[str] = mapped_column(String(16), default="global", nullable=False)  # global | game
    game_id: Mapped[Optional[str]] = mapped_column(String(64), nullable=True, index=True)
    title: Mapped[str] = mapped_column(String(128), nullable=False)
    content: Mapped[str] = mapped_column(Text().with_variant(LONGTEXT(), "mysql"), nullable=False)
    enabled: Mapped[bool] = mapped_column(Boolean, default=True, server_default=text("1"), nullable=False)
    sort_order: Mapped[int] = mapped_column(Integer, default=0, server_default=text("0"), nullable=False)
    popup_mode: Mapped[str] = mapped_column(String(16), default="every_open", server_default="every_open", nullable=False)
    start_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    end_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    countdown_seconds: Mapped[int] = mapped_column(Integer, default=0, server_default=text("0"), nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    updated_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), server_default=func.now(), onupdate=func.now())


class NativeMenuDaily(Base):
    """新 mod 菜单的按日活跃台账（北京时间自然日，每日每设备一行；仅游客/账号）。"""

    __tablename__ = "native_menu_daily"
    __table_args__ = (UniqueConstraint("stat_day", "game_id", "device_id", name="uq_native_menu_daily"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    stat_day: Mapped[str] = mapped_column(String(10), index=True, nullable=False)
    game_id: Mapped[str] = mapped_column(String(64), index=True, nullable=False)
    device_id: Mapped[str] = mapped_column(String(128), nullable=False)
    identity: Mapped[str] = mapped_column(String(16), default="guest", nullable=False)
    wp_user_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True)
    first_seen_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    last_seen_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    report_count: Mapped[int] = mapped_column(Integer, default=0, nullable=False)


class MenuCoreBuild(Base):
    """菜单核心构建登记（悬浮球/菜单核心防二改倒卖；自动登记，后台可撤销）。"""

    __tablename__ = "menu_core_builds"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    core_build_id: Mapped[str] = mapped_column(String(128), unique=True, index=True, nullable=False)
    core_version: Mapped[str] = mapped_column(String(64), default="", nullable=False)
    manifest_json: Mapped[str] = mapped_column(Text().with_variant(LONGTEXT(), "mysql"), nullable=False)
    signature: Mapped[str] = mapped_column(String(256), default="", nullable=False)
    core_hash: Mapped[str] = mapped_column(String(128), default="", nullable=False)
    verify_key: Mapped[str] = mapped_column(String(128), nullable=False)  # 构建验证密钥 hex（challenge proof/HMAC）
    watermark: Mapped[str] = mapped_column(String(128), default="", nullable=False)
    games_json: Mapped[str] = mapped_column(Text, nullable=False, default="[]")
    status: Mapped[str] = mapped_column(String(16), default="active", index=True, nullable=False)
    registered_by: Mapped[str] = mapped_column(String(64), default="", nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    revoked_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    last_seen_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    request_count: Mapped[int] = mapped_column(Integer, default=0, nullable=False)


class GuardChallenge(Base):
    """Guard 握手一次性挑战。"""

    __tablename__ = "guard_challenges"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    challenge: Mapped[str] = mapped_column(String(128), unique=True, index=True, nullable=False)
    core_build_id: Mapped[str] = mapped_column(String(128), index=True, nullable=False)
    device_id: Mapped[str] = mapped_column(String(128), nullable=False)
    install_id: Mapped[str] = mapped_column(String(128), nullable=False)
    client_nonce: Mapped[str] = mapped_column(String(128), default="", nullable=False)
    server_nonce: Mapped[str] = mapped_column(String(128), nullable=False)
    expires_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), nullable=False)
    used: Mapped[bool] = mapped_column(Boolean, default=False, nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class GuardSession(Base):
    """Guard 会话：由核心验证密钥派生会话密钥，用于请求签名与配置下发加密。"""

    __tablename__ = "guard_sessions"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    session_id: Mapped[str] = mapped_column(String(128), unique=True, index=True, nullable=False)
    core_build_id: Mapped[str] = mapped_column(String(128), index=True, nullable=False)
    device_id: Mapped[str] = mapped_column(String(128), index=True, nullable=False)
    install_id: Mapped[str] = mapped_column(String(128), nullable=False)
    session_key: Mapped[str] = mapped_column(String(128), nullable=False)
    expires_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), nullable=False)
    revoked: Mapped[bool] = mapped_column(Boolean, default=False, nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    last_seen_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)


class GuardEvent(Base):
    """防御风控事件日志（不记录明文密钥/完整请求体）。"""

    __tablename__ = "guard_events"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now(), index=True)
    core_build_id: Mapped[str] = mapped_column(String(128), default="", index=True, nullable=False)
    device_id: Mapped[str] = mapped_column(String(128), default="", index=True, nullable=False)
    game_id: Mapped[str] = mapped_column(String(64), default="", nullable=False)
    event_type: Mapped[str] = mapped_column(String(64), default="", index=True, nullable=False)
    reason: Mapped[str] = mapped_column(String(128), default="", nullable=False)
    detail: Mapped[str] = mapped_column(String(512), default="", nullable=False)
    ip: Mapped[str] = mapped_column(String(64), default="", nullable=False)
