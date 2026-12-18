"""社区账号登录（auth_mode=account）离线回归 —— 2026-12-01。

只跑临时 SQLite：星光侧用临时库验证会话/在线/事件，社区侧（WordPress）另建一个
临时 SQLite 模拟 wp_users / wp_usermeta / wp_options，并替换 wp_auth 的 engine 获取方式。
不连生产、不读真实社区库、不打印任何口令或密钥内容。

覆盖：
- 账号登录成功：返回 token 与 account（含 VIP 等级名），在线行 identity=account
- 密码错 / 无此账号：统一 401 且响应体完全一致（不泄露用户存在性）
- 旧 games 表非 account 模式：403 account_auth_disabled；新菜单游戏只看 enabled（auth_mode 不关闭账号登录）
- 单设备在线：第 2 台登录撤销第 1 台会话，旧 token 心跳 401（原因 kicked）
- 卡密登录路径不受影响
- 账号心跳重新读 VIP：过期即降级（vip_level=0 / vip_name=None）
- 登录日志：login_ok 带 wp_user_id 与 identity=account，detail 不含口令
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
from unittest import mock

from starlette.requests import Request

_TMP = tempfile.mkdtemp(prefix="auth-account-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

# 账号登录同样要签 v2 票：临时测试密钥（现生成、随临时目录丢弃）
os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi import HTTPException  # noqa: E402
from sqlalchemy import create_engine, text  # noqa: E402

from app.database import Base, SessionLocal, engine  # noqa: E402
from app.models import AuthEvent, CardKey, FeatureFlag, Game, OnlinePresence, SessionToken  # noqa: E402
from app.native_menu_models import NativeMenuGame  # noqa: E402
from app.routers import admin as admin_router  # noqa: E402
from app.routers import client as client_router  # noqa: E402
from app.schemas import PresenceRequest  # noqa: E402
from app.security import utcnow  # noqa: E402
from app.services import auth_service, wp_auth  # noqa: E402

Base.metadata.create_all(bind=engine)

DEV_A = "dev_" + "1" * 32
DEV_B = "dev_" + "2" * 32
DEV_CARD = "dev_" + "3" * 32

WP_PASSWORD = "Secret#123"
WP_USER_ID = 5920001
WP_LOGIN = "starry_tester"
WP_EMAIL = "Tester@Example.COM"
WP_DISPLAY = "星光测试员"


def _req(peer: str = "10.0.0.9", headers: dict | None = None) -> Request:
    raw = [(k.lower().encode(), v.encode()) for k, v in (headers or {}).items()]
    return Request({"type": "http", "headers": raw, "client": (peer, 1234)})


def _php_str(value: str) -> str:
    return 's:%d:"%s";' % (len(value.encode("utf-8")), value)


def _zibll_options(vip_levels: dict[int, tuple[str, str]]) -> bytes:
    """构造最小可解析的 zibll_options（PHP serialize）。level -> (名称, 开关)。"""
    body = ""
    for level, (name, switch) in vip_levels.items():
        body += _php_str("pay_user_vip_%d_name" % level) + _php_str(name)
        body += _php_str("pay_user_vip_%d_s" % level) + _php_str(switch)
    # 合法 PHP 序列化：a:<个数>:{...}（个数与 "{" 之间必须有 ":"）
    return ("a:%d:{%s}" % (len(vip_levels) * 2, body)).encode("utf-8")


class AccountLoginTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.wp_engine = create_engine("sqlite:///%s/wp.db" % _TMP, future=True)
        with cls.wp_engine.begin() as conn:
            conn.execute(
                text(
                    "CREATE TABLE wp_users (ID INTEGER PRIMARY KEY, user_login VARCHAR(60), "
                    "user_email VARCHAR(100), user_pass VARCHAR(255), display_name VARCHAR(250))"
                )
            )
            conn.execute(
                text(
                    "CREATE TABLE wp_usermeta (umeta_id INTEGER PRIMARY KEY AUTOINCREMENT, "
                    "user_id INTEGER, meta_key VARCHAR(255), meta_value TEXT)"
                )
            )
            conn.execute(
                text(
                    "CREATE TABLE wp_options (option_id INTEGER PRIMARY KEY AUTOINCREMENT, "
                    "option_name VARCHAR(191), option_value TEXT)"
                )
            )
        # 用 wp_auth 自己的实现生成密码串（与 WP 7.x 落盘格式一致：$wp$2y$...）
        cls.password_hash = wp_auth.wp_hash_password(WP_PASSWORD)
        with cls.wp_engine.begin() as conn:
            conn.execute(
                text(
                    "INSERT INTO wp_users (ID, user_login, user_email, user_pass, display_name) "
                    "VALUES (:uid, :login, :email, :pwd, :name)"
                ),
                {
                    "uid": WP_USER_ID,
                    "login": WP_LOGIN,
                    "email": WP_EMAIL,
                    "pwd": cls.password_hash,
                    "name": WP_DISPLAY,
                },
            )
            conn.execute(
                text(
                    "INSERT INTO wp_usermeta (user_id, meta_key, meta_value) "
                    "VALUES (:uid, 'vip_level', '2'), (:uid, 'vip_exp_date', 'Permanent')"
                ),
                {"uid": WP_USER_ID},
            )
            conn.execute(
                text(
                    "INSERT INTO wp_options (option_name, option_value) "
                    "VALUES ('zibll_options', :blob)"
                ),
                {
                    "blob": _zibll_options({2: ("黄金VIP", "1"), 3: ("关闭的等级", "0")}).decode(
                        "utf-8"
                    )
                },
            )
        cls._patch = mock.patch.object(
            wp_auth, "get_wp_engine", staticmethod(lambda: cls.wp_engine)
        )
        cls._patch.start()

    @classmethod
    def tearDownClass(cls):
        cls._patch.stop()
        cls.wp_engine.dispose()

    def _reset_wp_state(self, level: int = 2, exp: str = "Permanent") -> None:
        """把社区库的 VIP 元数据复位（用例之间不互相串味），并清掉进程内缓存。"""
        with self.wp_engine.begin() as conn:
            conn.execute(
                text(
                    "UPDATE wp_usermeta SET meta_value = :lv "
                    "WHERE user_id = :uid AND meta_key = 'vip_level'"
                ),
                {"lv": str(level), "uid": WP_USER_ID},
            )
            conn.execute(
                text(
                    "UPDATE wp_usermeta SET meta_value = :exp "
                    "WHERE user_id = :uid AND meta_key = 'vip_exp_date'"
                ),
                {"exp": exp, "uid": WP_USER_ID},
            )
        wp_auth.clear_caches()

    def setUp(self):
        self.db = SessionLocal()
        self._reset_wp_state()
        self.gid = "acc_%d" % id(self)
        self.db.add(
            Game(
                game_id=self.gid,
                name="账号游戏",
                enabled=True,
                auth_mode="account",
                card_auth_enabled=False,
            )
        )
        self.db.add(FeatureFlag(game_id=self.gid, feat_num=1, name="f1", enabled=True))
        self.db.commit()

    def tearDown(self):
        self.db.close()

    # ---------------------------------------------------------------- 工具

    def _login(self, game_id=None, device_id=DEV_A, password=WP_PASSWORD, username=WP_LOGIN):
        return auth_service.login_account(
            self.db, username, password, game_id or self.gid, device_id
        )

    def _presence(self, game_id, device_id):
        return (
            self.db.query(OnlinePresence)
            .filter(OnlinePresence.game_id == game_id, OnlinePresence.device_id == device_id)
            .first()
        )

    # ---------------------------------------------------------------- 用例

    def test_login_success_returns_token_and_vip(self):
        out = self._login()
        self.assertTrue(out["token"])
        self.assertIn("grant2", out)
        self.assertIsNone(out["card"], "账号会话没有卡密")
        acc = out["account"]
        self.assertEqual(acc["wp_user_id"], WP_USER_ID)
        self.assertEqual(acc["username"], WP_LOGIN)
        self.assertEqual(acc["display_name"], WP_DISPLAY)
        self.assertEqual(acc["vip_level"], 2)
        self.assertEqual(acc["vip_name"], "黄金VIP")
        self.assertEqual(acc["vip_exp_date"], "Permanent")
        # bootstrap 必须声明 auth_mode=account，且不派生 card_auth_enabled
        self.assertEqual(out["bootstrap"]["auth_mode"], "account")
        self.assertFalse(out["bootstrap"]["card_auth_enabled"])
        # 会话：card_id 空、wp_user_id 有值
        sess = self.db.query(SessionToken).filter(SessionToken.token == out["token"]).one()
        self.assertIsNone(sess.card_id)
        self.assertEqual(sess.wp_user_id, WP_USER_ID)
        self.assertEqual(sess.wp_username, WP_LOGIN)
        # 在线行：identity=account + wp_user_id
        row = self._presence(self.gid, DEV_A)
        self.assertEqual(row.identity, "account")
        self.assertEqual(row.wp_user_id, WP_USER_ID)
        self.assertIsNone(row.card_id)

    def test_login_by_email_is_case_insensitive(self):
        out = self._login(username="tester@example.com")
        self.assertEqual(out["account"]["wp_user_id"], WP_USER_ID)

    def test_wrong_password_and_unknown_user_are_indistinguishable(self):
        with self.assertRaises(HTTPException) as bad_pwd:
            self._login(password="wrong-password")
        with self.assertRaises(HTTPException) as no_user:
            self._login(username="no_such_user_at_all", password="whatever")
        for ctx in (bad_pwd, no_user):
            self.assertEqual(ctx.exception.status_code, 401)
            self.assertEqual(str(ctx.exception.detail), auth_service.ACCOUNT_BAD_CREDENTIALS)
        # 失败不得留下会话/在线行（只看本用例的 game_id，避免与其它用例串味）
        self.assertEqual(
            self.db.query(SessionToken)
            .filter(
                SessionToken.wp_user_id == WP_USER_ID,
                SessionToken.game_id == self.gid,
            )
            .count(),
            0,
        )
        self.assertIsNone(self._presence(self.gid, DEV_A))

    def test_game_without_account_mode_is_rejected(self):
        off_gid = "off_%d" % id(self)
        card_gid = "card_%d" % id(self)
        self.db.add(Game(game_id=off_gid, name="免登录", enabled=True, auth_mode="off"))
        self.db.add(
            Game(
                game_id=card_gid,
                name="卡密",
                enabled=True,
                auth_mode="card",
                card_auth_enabled=True,
            )
        )
        self.db.commit()
        for gid in (off_gid, card_gid, "unregistered_game_xyz"):
            with self.assertRaises(HTTPException) as ctx:
                self._login(game_id=gid)
            self.assertEqual(ctx.exception.status_code, 403)
            self.assertEqual(str(ctx.exception.detail), auth_service.ACCOUNT_AUTH_DISABLED)

    def test_native_menu_game_login_decoupled_from_auth_mode(self):
        """新 mod 菜单：只登记 native_menu_games；auth_mode 只控功能是否要求登录，不禁用账号身份。"""
        gid = "native_%d" % id(self)
        self.db.add(NativeMenuGame(game_id=gid, name="新菜单游戏", enabled=True, auth_mode="account"))
        self.db.commit()
        out = self._login(game_id=gid)
        self.assertTrue(out["token"])
        sess = self.db.query(SessionToken).filter(SessionToken.token == out["token"]).one()
        self.assertEqual(sess.game_id, gid)
        hb = auth_service.heartbeat(self.db, out["token"], gid, DEV_A)
        self.assertEqual(hb["account"]["wp_user_id"], WP_USER_ID)
        # 切到 off（免登录）：旧账号会话心跳不被撤销，新登录仍可作为自愿登录成功
        ng = self.db.query(NativeMenuGame).filter(NativeMenuGame.game_id == gid).one()
        ng.auth_mode = "off"
        self.db.commit()
        hb_off = auth_service.heartbeat(self.db, out["token"], gid, DEV_A)
        self.assertEqual(hb_off["account"]["wp_user_id"], WP_USER_ID)
        out2 = self._login(game_id=gid, device_id=DEV_B)
        self.assertTrue(out2["token"])
        sess2 = self.db.query(SessionToken).filter(SessionToken.token == out2["token"]).one()
        self.assertFalse(sess2.revoked)
        # 只有停用游戏（enabled=false）才拒绝账号登录并撤销会话
        ng.enabled = False
        self.db.commit()
        with self.assertRaises(HTTPException) as ctx:
            self._login(game_id=gid, device_id=DEV_A)
        self.assertEqual(ctx.exception.status_code, 403)
        with self.assertRaises(HTTPException) as hb_err:
            auth_service.heartbeat(self.db, out2["token"], gid, DEV_B)
        self.assertEqual(hb_err.exception.status_code, 403)
        sess2 = self.db.query(SessionToken).filter(SessionToken.token == out2["token"]).one()
        self.assertTrue(sess2.revoked)

    def test_native_menu_register_gate_uses_new_game_list(self):
        gid = "native_reg_%d" % id(self)
        ng = NativeMenuGame(game_id=gid, name="新菜单注册", enabled=True, auth_mode="account")
        self.db.add(ng)
        self.db.commit()
        self.assertTrue(auth_service._require_account_game(self.db, gid))  # noqa: SLF001
        # 免登录模式仍允许自愿注册社区账号（auth_mode 不关闭账号身份）
        ng.auth_mode = "off"
        self.db.commit()
        self.assertTrue(auth_service._require_account_game(self.db, gid))  # noqa: SLF001
        # 停用游戏才拒绝
        ng.enabled = False
        self.db.commit()
        with self.assertRaises(HTTPException) as ctx:
            auth_service._require_account_game(self.db, gid)  # noqa: SLF001
        self.assertEqual(ctx.exception.status_code, 403)

    def test_second_login_revokes_first(self):
        first = self._login(device_id=DEV_A)
        second = self._login(device_id=DEV_B)
        self.assertNotEqual(first["token"], second["token"])
        old = self.db.query(SessionToken).filter(SessionToken.token == first["token"]).one()
        self.assertTrue(old.revoked, "第 2 台登录必须撤销旧会话（单设备在线）")
        with self.assertRaises(HTTPException) as ctx:
            auth_service.heartbeat(self.db, first["token"], self.gid, DEV_A)
        self.assertEqual(ctx.exception.status_code, 401)
        self.assertEqual(str(ctx.exception.detail), auth_service.ACCOUNT_KICKED)
        # 新会话照常可用
        hb = auth_service.heartbeat(self.db, second["token"], self.gid, DEV_B)
        self.assertEqual(hb["account"]["wp_user_id"], WP_USER_ID)
        self.assertIsNone(hb["card"])

    def test_heartbeat_downgrades_expired_vip(self):
        out = self._login()
        self.assertEqual(out["account"]["vip_name"], "黄金VIP")
        with self.wp_engine.begin() as conn:
            conn.execute(
                text(
                    "UPDATE wp_usermeta SET meta_value = '2020-01-01 23:59:59' "
                    "WHERE user_id = :uid AND meta_key = 'vip_exp_date'"
                ),
                {"uid": WP_USER_ID},
            )
        wp_auth.clear_caches()
        hb = auth_service.heartbeat(self.db, out["token"], self.gid, DEV_A)
        self.assertEqual(hb["account"]["vip_level"], 0)
        self.assertIsNone(hb["account"]["vip_name"])
        self.assertEqual(hb["account"]["vip_exp_date"], "2020-01-01 23:59:59")

    def test_disabled_vip_level_is_not_treated_as_vip(self):
        with self.wp_engine.begin() as conn:
            conn.execute(
                text(
                    "UPDATE wp_usermeta SET meta_value = '3' "
                    "WHERE user_id = :uid AND meta_key = 'vip_level'"
                ),
                {"uid": WP_USER_ID},
            )
        wp_auth.clear_caches()
        out = self._login()
        self.assertEqual(out["account"]["vip_level"], 0, "等级开关关闭 ⇒ 视为无 VIP")
        self.assertIsNone(out["account"]["vip_name"])

    def test_account_game_bootstrap_has_no_open_grant(self):
        """account 模式不给游客 open 票（必须先登录）；off 模式照旧发。"""
        boot = auth_service.bootstrap_with_grant(self.db, self.gid, device_id=DEV_A)
        self.assertEqual(boot["auth_mode"], "account")
        self.assertNotIn("grant2", boot, "账号模式未登录不得下发功能票")
        off_gid = "openb_%d" % id(self)
        self.db.add(Game(game_id=off_gid, name="免登录", enabled=True, auth_mode="off"))
        self.db.add(FeatureFlag(game_id=off_gid, feat_num=1, name="f1", enabled=True))
        self.db.commit()
        boot_open = auth_service.bootstrap_with_grant(
            self.db, off_gid, device_id="dev_" + "9" * 32
        )
        self.assertEqual(boot_open["auth_mode"], "off")
        self.assertIn("grant2", boot_open)

    def test_card_login_path_unaffected(self):
        card_gid = "cardok_%d" % id(self)
        self.db.add(
            Game(
                game_id=card_gid,
                name="卡密游戏",
                enabled=True,
                auth_mode="card",
                card_auth_enabled=True,
            )
        )
        self.db.add(FeatureFlag(game_id=card_gid, feat_num=1, name="f1", enabled=True))
        card = CardKey(
            key_code="ACC-TEST-CARD-" + str(id(self))[-4:],
            scope="game",
            game_id=card_gid,
            status="unused",
            duration_type="day",
            max_uses=0,
            max_devices=1,
        )
        self.db.add(card)
        self.db.commit()
        out = auth_service.login_card(self.db, card.key_code, card_gid, DEV_CARD)
        # 卡密登录响应保持原样：不含 account 键（老客户端无需感知）
        self.assertNotIn("account", out)
        self.assertEqual(out["card"]["key_code"], card.key_code)
        self.assertTrue(out["bootstrap"]["card_auth_enabled"])
        self.assertEqual(out["bootstrap"]["auth_mode"], "card")
        hb = auth_service.heartbeat(self.db, out["token"], card_gid, DEV_CARD)
        self.assertEqual(hb["card"]["key_code"], card.key_code)

    def test_login_event_has_account_identity_and_no_password(self):
        self._login()
        ev = (
            self.db.query(AuthEvent)
            .filter(AuthEvent.event_type == "login_ok", AuthEvent.game_id == self.gid)
            .order_by(AuthEvent.id.desc())
            .first()
        )
        self.assertIsNotNone(ev)
        self.assertEqual(ev.identity, "account")
        self.assertEqual(ev.wp_user_id, WP_USER_ID)
        self.assertEqual(ev.result, "ok")
        self.assertEqual(ev.detail, "wp#%d" % WP_USER_ID)
        self.assertNotIn(WP_PASSWORD, ev.detail or "")

    def test_heartbeat_failure_event_identity_is_account(self):
        """心跳失败事件要能区分身份：账号会话标 account（设备日志不能把账号当成卡密/游客）。"""
        from app.routers import client as client_router

        out = self._login()
        self.assertEqual(
            client_router._session_identity(self.db, out["token"]),  # noqa: SLF001
            ("account", WP_USER_ID),
        )
        # 查不到/非账号会话一律 None，不猜身份
        self.assertEqual(
            client_router._session_identity(self.db, "no-such-token"),  # noqa: SLF001
            (None, None),
        )
        self.assertEqual(
            client_router._session_identity(self.db, ""),  # noqa: SLF001
            (None, None),
        )

    def test_failed_login_event_records_reason(self):
        with self.assertRaises(HTTPException):
            self._login(password="wrong-password")
        ev = (
            self.db.query(AuthEvent)
            .filter(AuthEvent.event_type == "login_fail", AuthEvent.game_id == self.gid)
            .order_by(AuthEvent.id.desc())
            .first()
        )
        self.assertIsNotNone(ev)
        self.assertEqual(ev.reason, "bad_credentials")
        self.assertEqual(ev.identity, "account")
        self.assertEqual(ev.result, "deny")

    # ------------------------------------------------ 设备日志：账号邮箱（2026-12-04）

    def _events(self, **kwargs):
        params = dict(
            device_id=None, card_id=None, game_id=None, account=None, event_type=None,
            result=None, identity=None, from_at=None, to_at=None,
            page=1, page_size=50, _={}, db=self.db,
        )
        params.update(kwargs)
        return admin_router.list_events(**params)

    def test_find_wp_users_by_ids_batch(self):
        out = wp_auth.find_wp_users_by_ids([WP_USER_ID, WP_USER_ID, 999999999])
        self.assertEqual(list(out), [WP_USER_ID])
        self.assertEqual(out[WP_USER_ID]["user_email"], WP_EMAIL)
        self.assertEqual(out[WP_USER_ID]["user_login"], WP_LOGIN)
        self.assertEqual(wp_auth.find_wp_users_by_ids([]), {})

    def test_device_log_shows_account_email(self):
        self._login()
        out = self._events(game_id=self.gid)
        row = next(r for r in out["data"] if r["wp_user_id"] == WP_USER_ID)
        self.assertEqual(row["identity"], "account")
        self.assertEqual(row["account_email"], WP_EMAIL)
        self.assertEqual(row["account_username"], WP_LOGIN)

    def test_device_log_account_filter_matches_email_and_username(self):
        self._login()
        by_email = self._events(game_id=self.gid, account=WP_EMAIL)
        by_login = self._events(game_id=self.gid, account=WP_LOGIN)
        missing = self._events(game_id=self.gid, account="no-such-user@example.com")
        self.assertGreaterEqual(by_email["meta"]["total"], 1)
        self.assertEqual(by_email["meta"]["total"], by_login["meta"]["total"])
        self.assertEqual(missing["meta"]["total"], 0)
        self.assertEqual(missing["data"], [])

    def test_device_log_game_filter(self):
        self._login()
        self.assertGreaterEqual(self._events(game_id=self.gid)["meta"]["total"], 1)
        self.assertEqual(self._events(game_id="no_such_game")["meta"]["total"], 0)

    def test_device_log_degrades_when_wp_lookup_fails(self):
        self._login()
        with mock.patch.object(
            wp_auth, "find_wp_users_by_ids", side_effect=wp_auth.WpLookupError("down")
        ):
            out = self._events(game_id=self.gid)
        row = next(r for r in out["data"] if r["wp_user_id"] == WP_USER_ID)
        self.assertIsNone(row["account_email"])
        self.assertIsNone(row["account_username"])
        self.assertEqual(row["wp_user_id"], WP_USER_ID)  # 回退信息仍在，前端显示 账号#ID

    # ------------------------------------------------ 单设备在线 / 账号模式在线（2026-12-04）

    def test_login_downgrades_other_account_presence(self):
        now = utcnow()
        self.db.add(
            OnlinePresence(
                game_id=self.gid,
                device_id=DEV_B,
                identity="account",
                wp_user_id=WP_USER_ID,
                last_seen_at=now,
                created_at=now,
                last_authenticated_at=now,
            )
        )
        self.db.commit()

        self._login(device_id=DEV_A)

        old = (
            self.db.query(OnlinePresence)
            .filter_by(game_id=self.gid, device_id=DEV_B)
            .one()
        )
        self.assertEqual(old.identity, "guest")
        self.assertIsNone(old.wp_user_id)
        new = (
            self.db.query(OnlinePresence)
            .filter_by(game_id=self.gid, device_id=DEV_A)
            .one()
        )
        self.assertEqual(new.identity, "account")
        self.assertEqual(new.wp_user_id, WP_USER_ID)

    def test_presence_account_mode_requires_valid_session(self):
        no_token = client_router.presence(
            PresenceRequest(game_id=self.gid, device_id=DEV_A), _req(), self.db
        )
        self.assertFalse(no_token["data"]["counted"])
        self.assertEqual(
            self.db.query(OnlinePresence)
            .filter_by(game_id=self.gid, device_id=DEV_A)
            .count(),
            0,
        )

        login = self._login(device_id=DEV_A)
        with_token = client_router.presence(
            PresenceRequest(game_id=self.gid, device_id=DEV_A, token=login["token"]),
            _req(),
            self.db,
        )
        self.assertTrue(with_token["data"]["counted"])
        self.assertEqual(with_token["data"]["identity"], "account")

    def test_bootstrap_account_mode_skips_presence(self):
        auth_service.bootstrap_with_grant(self.db, self.gid, device_id=DEV_B, logged_in=False)
        self.assertEqual(
            self.db.query(OnlinePresence)
            .filter_by(game_id=self.gid, device_id=DEV_B)
            .count(),
            0,
        )

    def test_derive_wp_db_url_keeps_password(self):
        """派生社区库连接串必须保留真实口令：str(URL) 会把口令渲染成 '***'，生产上直接 1045。"""
        src = "mysql+pymysql://starlight_mod:p%40ssw0rd@127.0.0.1:3306/starlight_mod?charset=utf8mb4"
        out = wp_auth.derive_wp_db_url(src)
        self.assertIn("p%40ssw0rd@", out, "口令被隐藏成 *** 会让社区库连接 1045")
        self.assertNotIn("***", out)
        self.assertIn("/wp_59226015", out)
        self.assertIn("charset=utf8mb4", out)


class WpAuthCompatTest(unittest.TestCase):
    """社区账号校验层的兼容性回归（不连库，纯函数）。

    - 黄金向量：一段固定的 WP 6.8+ 落盘哈希 + 已知口令，独立于运行时 gensalt 验证 wp_check_password
    - 独立实现比对：直接 bcrypt.checkpw(base64(hmac_sha384))，两条路径结论必须一致
    - zibll_options 结构：Zibll 的 option 是 a/N/s/i/b/d/O 混排，解析器不得因对象/浮点报废整份配置
    """

    # 口令 "starry-golden-pw" 的 WP 7.x 落盘串（由 bcrypt 固定 salt 生成后固化，作为黄金向量）
    GOLDEN_PASSWORD = "starry-golden-pw"
    GOLDEN_HASH_2Y = (
        "$wp$2y$10$5W5ByAV68lpQ.r6yLsrPyO6IJYzShpBlIuuDpU1LnVMsep6ExZWlW"
    )
    GOLDEN_HASH_2B = (
        "$wp$2b$10$5W5ByAV68lpQ.r6yLsrPyO6IJYzShpBlIuuDpU1LnVMsep6ExZWlW"
    )

    def test_golden_vector_accepts_known_password(self):
        self.assertTrue(wp_auth.wp_check_password(self.GOLDEN_PASSWORD, self.GOLDEN_HASH_2Y))
        self.assertTrue(wp_auth.wp_check_password(self.GOLDEN_PASSWORD, self.GOLDEN_HASH_2B))
        self.assertFalse(wp_auth.wp_check_password("starry-golden-PW", self.GOLDEN_HASH_2Y))
        self.assertFalse(wp_auth.wp_check_password("", self.GOLDEN_HASH_2Y))

    def test_matches_independent_implementation(self):
        """自己按 WP 口径重算一遍（bcrypt 直接吃 base64(hmac_sha384)），与实现互相印证。"""
        import base64
        import hashlib
        import hmac

        import bcrypt

        def independent_check(password: str, stored: str) -> bool:
            if not stored.startswith("$wp$"):
                return False
            pre = base64.b64encode(
                hmac.new(b"wp-sha384", password.encode("utf-8"), hashlib.sha384).digest()
            )
            return bcrypt.checkpw(pre, stored[3:].encode("utf-8"))

        for password in (self.GOLDEN_PASSWORD, "wrong-one", "密码一起哈希"):
            expected = independent_check(password, self.GOLDEN_HASH_2Y)
            self.assertEqual(
                wp_auth.wp_check_password(password, self.GOLDEN_HASH_2Y),
                expected,
                "wp_check_password 与独立实现结论必须一致：%r" % password,
            )

    def test_wp_hash_password_roundtrip_and_prefix(self):
        hashed = wp_auth.wp_hash_password("round#trip", rounds=6)
        # WP 落盘前缀是 $wp$2y$（bcrypt 只产出 $2b$，实现负责改写）
        self.assertTrue(hashed.startswith("$wp$2y$"), hashed[:12])
        self.assertTrue(wp_auth.wp_check_password("round#trip", hashed))
        self.assertFalse(wp_auth.wp_check_password("round#trip!", hashed))
        # 不认识的格式一律 False，不抛异常
        for bad in ("$P$Babcdefghij", "", "$wp$", "$wp$2y$not-a-hash"):
            self.assertFalse(wp_auth.wp_check_password("x", bad), bad)

    def test_zibll_options_mixed_types_parse(self):
        """a:N:{ s/i/b/d/N/O 混排 —— 断言类型与值都对，且不抛异常。"""
        raw = (
            b'a:7:{'
            # 中文按**字节数**计长度：黄金（各 3 字节）+ "VIP" = 9 字节
            b's:19:"pay_user_vip_2_name";s:9:"\xe9\xbb\x84\xe9\x87\x91VIP";'
            b's:16:"pay_user_vip_2_s";b:1;'
            b'i:0;d:1.5;'
            b's:5:"empty";N;'
            b's:6:"nested";a:1:{s:1:"x";b:1;}'
            # 带属性的对象：O: 的第三个数字是**属性个数**（不是字节长度），
            # 属性值里还嵌了一个数组 —— 必须逐个解析、不能按长度跳。
            b's:6:"object";O:8:"stdClass":2:{s:1:"a";i:1;s:1:"b";a:1:{i:0;i:2;}}'
            # 对象之后的键必须照常解析（旧实现按长度跳过，从这里往后全部报废）。
            b's:19:"pay_user_vip_3_name";s:3:"VIP";'
            b'}'
        )
        parsed = wp_auth.php_unserialize(raw)
        self.assertIsInstance(parsed, dict)
        self.assertEqual(parsed["pay_user_vip_2_name"], "黄金VIP")
        self.assertIs(parsed["pay_user_vip_2_s"], True)
        self.assertEqual(parsed[0], 1.5)
        self.assertIsNone(parsed["empty"])
        self.assertEqual(parsed["nested"], {"x": True})
        self.assertIsNone(parsed["object"], "对象按占位 None 跳过，不得拖垮整份配置")
        # 对象之后的键仍要解析出来（旧实现从 O: 开始就错位，这正是报废场景）
        self.assertEqual(parsed["pay_user_vip_3_name"], "VIP")
        self.assertEqual(len(parsed), 7, parsed)
        self.assertEqual(
            wp_auth._option_flag(parsed, "pay_user_vip_2_s"), True  # noqa: SLF001 - 同模块工具
        )
        self.assertEqual(
            wp_auth._option_name(parsed, "pay_user_vip_2_name"), "黄金VIP"  # noqa: SLF001
        )

    def test_zibll_options_object_followed_by_scalars(self):
        """O: 的第三个数字按「属性个数」解析：对象之后紧跟 s/i 键值对也要完整解析。"""
        raw = (
            b'a:4:{'
            b's:1:"o";O:8:"stdClass":1:{s:2:"k1";s:2:"v1";}'
            b's:1:"n";i:7;'
            b's:1:"t";s:2:"ok";'
            b's:1:"z";b:0;'
            b'}'
        )
        self.assertEqual(
            wp_auth.php_unserialize(raw),
            {"o": None, "n": 7, "t": "ok", "z": False},
        )

    def test_unserialize_warning_dedup_by_type_and_message(self):
        """同一失败只告一次；不同失败各告一次（按异常类型 + 消息前 40 字去重）。"""
        wp_auth._unserialize_warned.clear()  # noqa: SLF001 - 进程内去重集合
        with self.assertLogs(wp_auth.log, level="WARNING") as captured:
            wp_auth.php_unserialize(b"x:1;")  # 失败 A
            wp_auth.php_unserialize(b"x:1;")  # 同一失败：不再告
            wp_auth.php_unserialize(b"y:1;")  # 失败 B：换一条消息，应各告一次
        self.assertEqual(len(captured.records), 2, [r.getMessage() for r in captured.records])
        wp_auth._unserialize_warned.clear()  # noqa: SLF001

    def test_zibll_options_array_count_requires_colon(self):
        """a:N:{...} 的 N 后面必须有冒号；老的 a:N{...} 写法应判为非法（不是「凑巧能读」）。"""
        self.assertIsNone(wp_auth.php_unserialize(b"a:1{s:1:\"k\";s:1:\"v\";}"))
        self.assertEqual(
            wp_auth.php_unserialize(b'a:1:{s:1:"k";s:1:"v";}'), {"k": "v"}
        )

    def test_zibll_options_broken_input_returns_none(self):
        """坏数据只降级为 None（调用方按「无配置」处理），不得抛异常。"""
        for bad in (b'a:2:{s:1:"k";', b"x:1;", b"", b'O:8:"stdClass":99:{}'):
            self.assertIsNone(wp_auth.php_unserialize(bad), bad)


if __name__ == "__main__":
    unittest.main(verbosity=2)
