from __future__ import annotations

from datetime import datetime
from typing import Any, Optional

from sqlalchemy import (
    Boolean,
    DateTime,
    Integer,
    String,
    Text,
    UniqueConstraint,
    bindparam,
    case,
    func,
    literal,
    text,
)
from sqlalchemy.orm import Mapped, mapped_column

from .database import Base

# ---- 游戏登录模式三态（2026-12-01）----
# games.auth_mode 是权威字段：off=免登录（默认）/ card=卡密 / account=社区账号。
# games.card_auth_enabled 降级为派生/兼容字段（== auth_mode=='card'），老后台/老客户端仍读它。
AUTH_MODES = ("off", "card", "account")


def game_auth_mode(g) -> str:
    """取游戏的权威登录模式；历史行 auth_mode 为空时按 card_auth_enabled 兜底。"""
    mode = (getattr(g, "auth_mode", None) or "").strip().lower()
    if mode in AUTH_MODES:
        return mode
    return "card" if bool(getattr(g, "card_auth_enabled", False)) else "off"


class _DerivedProperty(property):
    """派生字段专用 property：类级被当作「可写列」解析时给出明确报错。

    SQLAlchemy 的 bulk update 不认 property，也不认 hybrid setter：它把类级属性当列，
    直接对值做赋值（实测会把布尔写进 auth_mode 变成 '0'/'1'）。这里补一个钩子，
    让那条路在 Python 侧就失败，并指向唯一正确写法。
    """

    def _bulk_update_tuples(self, value):  # SQLAlchemy bulk update 的取值钩子
        raise TypeError(
            "card_auth_enabled 是派生字段，禁止 bulk update："
            "请用 {Game.auth_mode: card_auth_enabled_case(True)} 显式写 CASE"
        )


class Game(Base):
    __tablename__ = "games"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    game_id: Mapped[str] = mapped_column(String(64), unique=True, index=True)
    name: Mapped[str] = mapped_column(String(128))
    # 菜单模板 id，对应 menu_templates.template_id；用于一键同步功能门控
    menu_template: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    enabled: Mapped[bool] = mapped_column(Boolean, default=True)
    # 权威登录模式三态（2026-12-01）：off=免登录 / card=卡密 / account=社区账号。
    # 一切读写以本列为准；card_auth_enabled 只是它的派生兼容字段（见下面的 property）。
    auth_mode: Mapped[str] = mapped_column(
        String(8), default="off", server_default="off", nullable=False
    )
    # 历史列 games.card_auth_enabled：只在「老库数据」层面还有意义（启动期回填要读它，
    # 老库/新库建表都要有这一列）。ORM 不直接用它，对外只暴露下面的 property。
    _card_auth_enabled_legacy: Mapped[Optional[bool]] = mapped_column(
        "card_auth_enabled", Boolean, nullable=True
    )

    @_DerivedProperty
    def card_auth_enabled(self) -> bool:
        """派生兼容字段（True == auth_mode=='card'）；老后台/老客户端仍按这个名字读写。"""
        return (self.auth_mode or "").strip().lower() == "card"

    @card_auth_enabled.setter
    def card_auth_enabled(self, value: Optional[bool]) -> None:
        """写 True → 'card'；写 False → 当前是 card 才降级 'off'，否则不动（不误伤 account）。

        **只对 ORM 对象赋值生效；禁止用它做 bulk update。**
        bulk update 不走 setter（它只认「列 + 值」），实测会把布尔直接写进 auth_mode，
        落成 '0'/'1' 脏值；所以类级那条路已被 _DerivedProperty 直接拦成 TypeError。
        批量改登录模式必须显式用 CASE：

            db.query(Game).update(
                {Game.auth_mode: card_auth_enabled_case(True)}, synchronize_session=False
            )
        """
        if value is None:
            return
        if value:
            self.auth_mode = "card"
        elif (self.auth_mode or "").strip().lower() == "card":
            self.auth_mode = "off"


    # 星光包下载渠道（JSON 数组 [{name,url}]，最多 3 个；旧数据为纯 URL 字符串）
    download_url: Mapped[Optional[str]] = mapped_column(String(2048), nullable=True)
    # 游戏渠道：2026-11-22 起改为多值，统一由 GameChannel 表维护。
    # 旧的 games.channel 列已在本日删除（先重启加载新代码，再 DROP COLUMN）。
    # 「请求更新」页是否展示该游戏（2026-11-22）；False=停用更新，前台不出现
    request_updates_enabled: Mapped[bool] = mapped_column(
        Boolean, default=True, server_default=text("1"), nullable=False
    )
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    # 最近编辑时间（后台每次修改游戏自动刷新）
    updated_at: Mapped[Optional[datetime]] = mapped_column(
        DateTime(timezone=True), nullable=True, onupdate=func.now()
    )


def card_auth_enabled_case(value: Any) -> Any:
    """card_auth_enabled 派生字段的**唯一** SQL 批量写入表达式（CASE）。

    语义与 Game.card_auth_enabled 的 setter 逐字一致：True → 'card'；False 只在当前是
    'card' 时降级 'off'（不误伤 'account'），其它情况原值不动。生成 SQL：

        SET auth_mode = CASE WHEN :card_auth_enabled THEN 'card'
                             ELSE CASE WHEN auth_mode = 'card' THEN 'off'
                                       ELSE auth_mode END END

    用法（bulk update 必须走这条，不能传 card_auth_enabled 本身）：

        db.query(Game).filter(...).update(
            {Game.auth_mode: card_auth_enabled_case(True)}, synchronize_session=False
        )
    """
    flag = bindparam("card_auth_enabled", bool(value), type_=Boolean)
    return case(
        (flag, literal("card")),
        else_=case(
            (Game.auth_mode == "card", literal("off")),
            else_=Game.auth_mode,
        ),
    )


class AdminUser(Base):
    __tablename__ = "admin_users"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    username: Mapped[str] = mapped_column(String(64), unique=True)
    password_hash: Mapped[str] = mapped_column(String(255))
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class CardKey(Base):
    __tablename__ = "card_keys"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    key_code: Mapped[str] = mapped_column(String(64), unique=True, index=True)
    # global | game
    scope: Mapped[str] = mapped_column(String(16), default="game")
    game_id: Mapped[Optional[str]] = mapped_column(String(64), nullable=True, index=True)
    # hour | day | month | year | permanent | count
    duration_type: Mapped[str] = mapped_column(String(16), default="day")
    # 次数卡：登录扣 1；时长卡也可附加 max_uses（0=不限次）
    max_uses: Mapped[int] = mapped_column(Integer, default=0)
    used_count: Mapped[int] = mapped_column(Integer, default=0)
    # unused | active | expired | banned | exhausted
    status: Mapped[str] = mapped_column(String(16), default="unused", index=True)
    expire_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    activated_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    device_id: Mapped[Optional[str]] = mapped_column(String(128), nullable=True, index=True)
    # v5 迁移后的旧设备 ID 别名（JSON 数组字符串）；仅用于过渡期兼容，不参与当前主绑定
    legacy_device_ids: Mapped[Optional[str]] = mapped_column(Text, nullable=True)
    # 设备上限（2026-10-31 一码多设备）：1=一机一码（默认，旧行为）；N=最多 N 台；0=不限台数
    # 实际绑定关系存 card_devices；本字段只决定「能不能再绑下一台」
    max_devices: Mapped[int] = mapped_column(
        Integer, default=1, server_default=text("1"), nullable=False
    )
    unbind_used: Mapped[bool] = mapped_column(Boolean, default=False)
    note: Mapped[Optional[str]] = mapped_column(String(255), nullable=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    updated_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now(), onupdate=func.now()
    )


class CardDevice(Base):
    """卡密 ↔ 设备绑定（2026-10-31 一码多设备）。

    一张卡最多 `CardKey.max_devices` 行（0=不限）。`card_keys.device_id` 降级为
    「首绑设备」兼容字段（客户端 device_bound / can_unbind 仍读它），由
    auth_service.sync_primary_device 维护，不再作为唯一绑定依据。
    """

    __tablename__ = "card_devices"
    __table_args__ = (UniqueConstraint("card_id", "device_id", name="uq_card_device"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    card_id: Mapped[int] = mapped_column(Integer, index=True)
    device_id: Mapped[str] = mapped_column(String(128), index=True)
    bound_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    last_seen_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now()
    )


class SessionToken(Base):
    __tablename__ = "session_tokens"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    token: Mapped[str] = mapped_column(String(128), unique=True, index=True)
    # 会话主体二选一：卡密会话存 card_id；社区账号会话存 wp_user_id（card_id 为空）
    card_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True, index=True)
    # 社区账号会话（2026-12-01）：WordPress 用户 ID 与登录名（用户名仅留档，便于后台追溯）
    wp_user_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True, index=True)
    wp_username: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    game_id: Mapped[str] = mapped_column(String(64), index=True)
    device_id: Mapped[str] = mapped_column(String(128), index=True)
    expires_at: Mapped[datetime] = mapped_column(DateTime(timezone=True))
    last_seen_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    revoked: Mapped[bool] = mapped_column(Boolean, default=False)


class Announcement(Base):
    __tablename__ = "announcements"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    scope: Mapped[str] = mapped_column(String(16), default="global")  # global | game
    game_id: Mapped[Optional[str]] = mapped_column(String(64), nullable=True, index=True)
    title: Mapped[str] = mapped_column(String(128))
    content: Mapped[str] = mapped_column(Text)
    enabled: Mapped[bool] = mapped_column(Boolean, default=True)
    sort_order: Mapped[int] = mapped_column(Integer, default=0)
    # always | logged_out | logged_in
    visibility: Mapped[str] = mapped_column(String(16), default="always")
    # every_open | once_device（每设备弹一次，客户端本地记已读）
    popup_mode: Mapped[str] = mapped_column(String(16), default="every_open")
    start_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    end_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    # 有 URL 才显示「立即前往」；空则菜单只显示关闭
    action_url: Mapped[Optional[str]] = mapped_column(String(512), nullable=True)
    action_label: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    # 2026-11-23 公告卡三按钮（后台可选、文案可自定义）：
    #   exit_enabled=「关闭程序」按钮开关；exit_label=其文案（空=客户端默认「退出游戏」）
    #   close_label=「关闭弹窗进游戏」文案（空=沿用旧行为「我知道了 / 关闭」）
    # 三者全空 + action_url 空 ⇒ 客户端表现与旧版完全一致。
    exit_enabled: Mapped[bool] = mapped_column(Boolean, default=False)
    exit_label: Mapped[Optional[str]] = mapped_column(String(32), nullable=True)
    close_label: Mapped[Optional[str]] = mapped_column(String(32), nullable=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    updated_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now(), onupdate=func.now()
    )


class FeatureFlag(Base):
    __tablename__ = "feature_flags"
    __table_args__ = (UniqueConstraint("game_id", "feat_num", name="uq_game_feat"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    game_id: Mapped[str] = mapped_column(String(64), index=True)
    feat_num: Mapped[int] = mapped_column(Integer)
    name: Mapped[str] = mapped_column(String(128))
    enabled: Mapped[bool] = mapped_column(Boolean, default=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class MenuTemplate(Base):
    """后台可维护的菜单模板（替代静态 menu_catalog 运行时读取）。"""

    __tablename__ = "menu_templates"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    template_id: Mapped[str] = mapped_column(String(64), unique=True, index=True)
    name: Mapped[str] = mapped_column(String(128))
    package: Mapped[Optional[str]] = mapped_column(String(128), nullable=True)
    source: Mapped[Optional[str]] = mapped_column(String(255), nullable=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    updated_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now(), onupdate=func.now()
    )


class MenuTemplateFeature(Base):
    __tablename__ = "menu_template_features"
    __table_args__ = (UniqueConstraint("template_id", "feat_num", name="uq_tpl_feat"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    template_id: Mapped[str] = mapped_column(String(64), index=True)
    feat_num: Mapped[int] = mapped_column(Integer)
    name: Mapped[str] = mapped_column(String(128))


class ToastMessage(Base):
    """开屏启动 Toast（菜单启动时按 sort_order 依次弹出）。"""

    __tablename__ = "toast_messages"
    __table_args__ = (UniqueConstraint("scope", "game_id", "toast_key", name="uq_toast"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    scope: Mapped[str] = mapped_column(String(16), default="global")
    game_id: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    # 内部唯一键；管理端不再手填，创建时自动生成 startup_*
    toast_key: Mapped[str] = mapped_column(String(64))
    content: Mapped[str] = mapped_column(String(255))
    toast_type: Mapped[str] = mapped_column(String(16), default="info")  # 开屏固定 info 星光样式
    enabled: Mapped[bool] = mapped_column(Boolean, default=True)
    sort_order: Mapped[int] = mapped_column(Integer, default=0)
    updated_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now(), onupdate=func.now()
    )


class OnlinePresence(Base):
    __tablename__ = "online_presence"
    __table_args__ = (UniqueConstraint("game_id", "device_id", name="uq_presence"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    game_id: Mapped[str] = mapped_column(String(64), index=True)
    device_id: Mapped[str] = mapped_column(String(128), index=True)
    card_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True)
    # 社区账号会话的在线归属（2026-12-01）；卡密在线行为 NULL，二者互斥
    wp_user_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True, index=True)
    last_seen_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    # 首次观察时间：**只有新写入的行才赋值**；加列前的历史行为 NULL（= unknown，不假装知道）
    created_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    # 最近一次「已认证」确认卡密关联的时间（login / heartbeat 成功才写）。
    # NULL = 本服务从未记录到验证证据（历史行同样是 NULL），不等价于「游客」。
    card_verified_at: Mapped[Optional[datetime]] = mapped_column(
        DateTime(timezone=True), nullable=True
    )
    # 最近一次服务端认证通过的活动时间（login 成功 / 带 token 的 heartbeat 成功）。
    # 与 card_verified_at 的区别：这是**活动事实**，解绑/撤销不会清空；
    # 看板对需卡游戏用它做窗口筛选，避免未认证 bootstrap 灌水影响活跃。
    # NULL = 无认证证据（历史行可为 NULL，不推测填充）。
    last_authenticated_at: Mapped[Optional[datetime]] = mapped_column(
        DateTime(timezone=True), nullable=True
    )

    # 2026-11-23（游客统计）：当前身份快照。card=最近一次是认证上报（login/带 token 心跳）；
    # guest=最近一次是未认证上报（bootstrap / 游客心跳）。写入规则见 services/presence.py：
    # 认证上报才置 card，未认证只置 guest，**永不把 card 覆盖回 guest**。
    identity: Mapped[Optional[str]] = mapped_column(String(8), nullable=True)
    # 最近一次「以游客身份」上报的时间（未带有效会话的 bootstrap / 游客心跳）。
    # NULL = 无游客上报证据（历史行同样是 NULL，不推测填充）。
    guest_seen_at: Mapped[Optional[datetime]] = mapped_column(
        DateTime(timezone=True), nullable=True
    )


class AuthEvent(Base):
    """登录/激活等客户端事件，供看板今日统计。"""

    __tablename__ = "auth_events"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    # login_ok | login_fail | activate | device_migrate | heartbeat_fail | bootstrap_reject
    event_type: Mapped[str] = mapped_column(String(32), index=True)
    game_id: Mapped[Optional[str]] = mapped_column(String(64), nullable=True, index=True)
    # 合法设备号原样存；非法/可疑只存 deviceid.device_fingerprint() 的 bad_xxx
    device_id: Mapped[Optional[str]] = mapped_column(String(128), nullable=True)
    card_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True)
    # 社区账号身份（2026-12-01）：账号登录事件带 wp_user_id；卡密/游客事件为 NULL
    wp_user_id: Mapped[Optional[int]] = mapped_column(Integer, nullable=True, index=True)
    detail: Mapped[Optional[str]] = mapped_column(String(255), nullable=True)
    # ok | deny | error —— 只有结果码，不放凭证
    result: Mapped[Optional[str]] = mapped_column(String(8), nullable=True)
    # bad_device | not_found | banned | expired | exhausted | device_mismatch | rate_limited | ...
    reason: Mapped[Optional[str]] = mapped_column(String(32), nullable=True)
    # 权威来源 = socket peer；ip_forwarded 仅在受信反代下采信，否则仅留档并标记未验证
    ip: Mapped[Optional[str]] = mapped_column(String(45), nullable=True)
    ip_forwarded: Mapped[Optional[str]] = mapped_column(String(45), nullable=True)
    ua: Mapped[Optional[str]] = mapped_column(String(120), nullable=True)
    request_id: Mapped[Optional[str]] = mapped_column(String(36), nullable=True)
    # 2026-11-23：身份快照。card=携带卡密/会话的上报；guest=无卡游客上报；NULL=历史行无证据
    identity: Mapped[Optional[str]] = mapped_column(String(8), nullable=True)
    # 同 (device, reason, ip) 在聚合窗口内被抑制的重复次数（保留首条，便于追溯且不刷爆）
    suppressed: Mapped[int] = mapped_column(Integer, default=0, server_default=text("0"), nullable=False)
    # 被抑制的重复失败最近一次发生时间（created_at 保留首条时间，便于"首条+抑制次数"口径）
    last_occurred_at: Mapped[Optional[datetime]] = mapped_column(
        DateTime(timezone=True), nullable=True
    )
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now(), index=True)


class EmailVerificationCode(Base):
    """注册邮箱验证码（原生注册接口用；只存 HMAC 哈希，不存明文）。"""

    __tablename__ = "email_verification_codes"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    email: Mapped[str] = mapped_column(String(100), index=True)
    purpose: Mapped[str] = mapped_column(
        String(16), default="register", server_default=text("'register'"), nullable=False
    )
    code_hash: Mapped[str] = mapped_column(String(64))
    expires_at: Mapped[datetime] = mapped_column(DateTime(timezone=True))
    used_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    attempts: Mapped[int] = mapped_column(
        Integer, default=0, server_default=text("0"), nullable=False
    )
    ip: Mapped[Optional[str]] = mapped_column(String(45), nullable=True)
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now(), index=True
    )


class AdminAuditLog(Base):
    """管理端操作审计。"""

    __tablename__ = "admin_audit_logs"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    admin_username: Mapped[str] = mapped_column(String(64), index=True)
    action: Mapped[str] = mapped_column(String(64), index=True)
    detail: Mapped[Optional[str]] = mapped_column(String(512), nullable=True)
    ip: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now(), index=True)


class SiteSetting(Base):
    """站点级配置（如定制 MOD QQ）。"""

    __tablename__ = "site_settings"

    key: Mapped[str] = mapped_column(String(64), primary_key=True)
    value: Mapped[str] = mapped_column(String(512), default="")


class TermsConfig(Base):
    """客户端「使用条款」弹窗内容（后台设置页可配置；单行 id=1）。"""

    __tablename__ = "terms_config"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    title: Mapped[str] = mapped_column(String(120), default="")
    subtitle: Mapped[str] = mapped_column(String(200), default="")
    highlight: Mapped[str] = mapped_column(String(200), default="")
    body: Mapped[str] = mapped_column(Text, default="")  # 每行一条
    email: Mapped[str] = mapped_column(String(200), default="")
    updated_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class GameChannel(Base):
    """游戏 ↔ 渠道（多值，2026-11-22）。

    后台游戏管理页可为一个游戏配多个渠道；前台「请求更新」表单只能选其中一个。
    渠道只由本表维护：旧的 games.channel 列已于 2026-11-22 删除。
    """

    __tablename__ = "game_channels"
    __table_args__ = (UniqueConstraint("game_id", "channel", name="uq_game_channel"),)

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    game_id: Mapped[str] = mapped_column(String(64), index=True)
    channel: Mapped[str] = mapped_column(String(64))
    # 后台展示顺序（越小越前）；留 0 表示不排序，按 id 兜底
    sort_order: Mapped[int] = mapped_column(Integer, default=0, server_default=text("0"), nullable=False)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class UpdateRequest(Base):
    """前台「请求更新」页的提交记录（2026-11-22）。

    一条 = 一个登录用户对某个游戏的一次请求。
    限流（自然日，按北京时间算）：
      · 同 wp_user_id + game_id → 当天最多 1 条
      · 同 wp_user_id          → 当天最多 3 个不同 game_id
    """

    __tablename__ = "update_requests"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    # 游戏：game_id 用于关联后台；game_name 是提交时快照，游戏改名/删除后仍可追溯
    game_id: Mapped[str] = mapped_column(String(64), index=True)
    game_name: Mapped[str] = mapped_column(String(128))
    # 该条选择的渠道（前台单选；游戏无渠道时该游戏不会出现在前台）
    channel: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    # 问题描述：前台限 100 字，列宽留余量存 300 字符
    problem: Mapped[str] = mapped_column(String(300))
    # 提交人（WordPress 账号；由 mu-plugin 服务端注入，前端无法伪造）
    wp_user_id: Mapped[int] = mapped_column(Integer, index=True)
    wp_username: Mapped[str] = mapped_column(String(64))
    # 权威来源 = socket peer（受信反代下取 X-Real-IP）；ip_forwarded 仅留档
    ip: Mapped[Optional[str]] = mapped_column(String(45), nullable=True)
    ip_forwarded: Mapped[Optional[str]] = mapped_column(String(45), nullable=True)
    ua: Mapped[Optional[str]] = mapped_column(String(120), nullable=True)
    # 设备指纹哈希（前端生成，仅用于「人数」去重，不在任何界面展示；可空）
    device_hash: Mapped[Optional[str]] = mapped_column(String(64), nullable=True, index=True)
    # pending | done | blacklisted（已处理 / 拉黑功能暂未开放，先留字段）
    status: Mapped[str] = mapped_column(
        String(16), default="pending", server_default=text("'pending'"), nullable=False, index=True
    )
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now(), index=True
    )
    processed_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    processed_by: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)


class WishRequest(Base):
    """前台「许愿游戏」页的提交记录（2026-11-22）。

    一条 = 一个登录用户许愿一款游戏。限流：同一 wp_user_id 每个自然日（北京时间）
    最多 1 条，且不分游戏（全局每天只能许愿一款）。

    游戏名由用户自由填写，没有 game_id：
      · game_name 是本次提交的原文快照（最新一条用于后台展示）
      · game_key  是归一化名字的哈希，把「原神」「 原神」「原　神」归并为同一款
    """

    __tablename__ = "wish_requests"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    # 分组键：归一化名字的 sha1 前 16 位（URL 安全，可直接进接口路径）
    game_key: Mapped[str] = mapped_column(String(32), index=True)
    # 展示名：提交原文快照，游戏写法变化不影响历史记录追溯
    game_name: Mapped[str] = mapped_column(String(128))
    # 归一化后的名字（排重用，不在任何界面展示）
    name_norm: Mapped[Optional[str]] = mapped_column(String(128), nullable=True)
    # 该条选择的渠道（前台单选：与「定制游戏」下拉同一套 8 项）
    channel: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
    # 许愿人（WordPress 账号；由 mu-plugin 服务端注入，前端无法伪造）
    wp_user_id: Mapped[int] = mapped_column(Integer, index=True)
    wp_username: Mapped[str] = mapped_column(String(64))
    # 权威来源 = socket peer（受信反代下取 X-Real-IP）；ip_forwarded 仅留档
    ip: Mapped[Optional[str]] = mapped_column(String(45), nullable=True)
    ip_forwarded: Mapped[Optional[str]] = mapped_column(String(45), nullable=True)
    ua: Mapped[Optional[str]] = mapped_column(String(120), nullable=True)
    # 设备指纹哈希（前端生成，仅用于「人数」去重，不在任何界面展示；可空）
    device_hash: Mapped[Optional[str]] = mapped_column(String(64), nullable=True, index=True)
    # pending | done | blacklisted（已处理 / 拉黑；拉黑本期未开放，先留字段）
    status: Mapped[str] = mapped_column(
        String(16), default="pending", server_default=text("'pending'"), nullable=False, index=True
    )
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True), server_default=func.now(), index=True
    )
    processed_at: Mapped[Optional[datetime]] = mapped_column(DateTime(timezone=True), nullable=True)
    processed_by: Mapped[Optional[str]] = mapped_column(String(64), nullable=True)
