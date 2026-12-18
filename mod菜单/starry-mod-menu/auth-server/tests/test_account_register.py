"""原生注册 / 发验证码 / 社区资料字段离线回归（2026-12-17）。

只跑临时 SQLite：不连生产、不发真邮件、不调用 PHP。
覆盖：QQ 邮箱校验、验证码哈希存储与冷却、错误次数/过期、注册成功自动登录、
账号资料里的积分/头像/邮箱字段、WP 创建失败与重复用户名映射。
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
from datetime import timedelta
from unittest import mock

_TMP = tempfile.mkdtemp(prefix="auth-register-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi import HTTPException  # noqa: E402
from sqlalchemy import create_engine, text  # noqa: E402

from app.database import Base, SessionLocal, engine  # noqa: E402
from app.models import EmailVerificationCode, Game, SessionToken  # noqa: E402
from app.services import auth_service, wp_auth  # noqa: E402
from app.security import utcnow  # noqa: E402

Base.metadata.create_all(bind=engine)

DEV = "dev_" + "a" * 32


class AccountRegisterTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.wp_engine = create_engine("sqlite:///%s/wp.db" % _TMP, future=True)
        with cls.wp_engine.begin() as conn:
            conn.execute(text(
                "CREATE TABLE wp_users (ID INTEGER PRIMARY KEY AUTOINCREMENT, "
                "user_login VARCHAR(60), user_nicename VARCHAR(50), user_email VARCHAR(100), "
                "user_pass VARCHAR(255), display_name VARCHAR(250))"
            ))
            conn.execute(text(
                "CREATE TABLE wp_usermeta (umeta_id INTEGER PRIMARY KEY AUTOINCREMENT, "
                "user_id INTEGER, meta_key VARCHAR(255), meta_value TEXT)"
            ))
            conn.execute(text(
                "CREATE TABLE wp_options (option_id INTEGER PRIMARY KEY AUTOINCREMENT, "
                "option_name VARCHAR(191), option_value TEXT)"
            ))
            conn.execute(text(
                "INSERT INTO wp_users (ID, user_login, user_nicename, user_email, user_pass, display_name) "
                "VALUES (700, 'existing_user', 'existing_user', 'taken@qq.com', 'x', 'existing_user')"
            ))
            conn.execute(text(
                "INSERT INTO wp_usermeta (user_id, meta_key, meta_value) "
                "VALUES (700, 'points', '55'), (700, 'custom_avatar', 'https://img.example/a.png')"
            ))
        cls._patch = mock.patch.object(
            wp_auth, "get_wp_engine", staticmethod(lambda: cls.wp_engine)
        )
        cls._patch.start()

    @classmethod
    def tearDownClass(cls):
        cls._patch.stop()
        cls.wp_engine.dispose()

    def setUp(self):
        self.db = SessionLocal()
        self.gid = "reg_%d" % id(self)
        self.db.add(Game(game_id=self.gid, name="注册测试", enabled=True, auth_mode="account",
                         card_auth_enabled=False))
        self.db.commit()
        self.email = "new_%d@qq.com" % id(self)
        self.username = "player%d" % (id(self) % 100000)
        self.mail_codes = []

    def tearDown(self):
        self.db.close()

    # ---------------------------------------------------------------- 工具
    def _mock_mail_ok(self, email, code):
        self.mail_codes.append((email, code))
        return {"ok": True}

    def _mock_create_wp_user(self, username, email, password, ip=None):
        with self.wp_engine.begin() as conn:
            res = conn.execute(text(
                "INSERT INTO wp_users (user_login, user_nicename, user_email, user_pass, display_name) "
                "VALUES (:u, :u, :e, :p, :u)"
            ), {"u": username, "e": email, "p": wp_auth.wp_hash_password(password)})
            uid = int(res.lastrowid)
            conn.execute(text(
                "INSERT INTO wp_usermeta (user_id, meta_key, meta_value) "
                "VALUES (:uid, 'points', '25'), (:uid, 'custom_avatar', '')"
            ), {"uid": uid})
        return {"ok": True, "user_id": uid}

    def _send_code(self, email=None):
        with mock.patch.object(wp_auth, "send_register_email", side_effect=self._mock_mail_ok):
            out = auth_service.send_register_code(self.db, email or self.email)
        return out

    def _register(self, code, username=None, email=None, password="Star2026+", gid=None):
        return auth_service.register_account(
            self.db, username or self.username, email or self.email, code, password,
            gid or self.gid, DEV,
        )

    # ---------------------------------------------------------------- 用例
    def test_send_code_validation_and_storage(self):
        with self.assertRaises(HTTPException) as ctx:
            self._send_code("abc@163.com")
        self.assertEqual(ctx.exception.status_code, 400)
        self.assertIn("QQ 邮箱", str(ctx.exception.detail))
        with self.assertRaises(HTTPException) as dup:
            self._send_code("taken@qq.com")
        self.assertEqual(dup.exception.status_code, 400)
        self.assertIn("已注册", str(dup.exception.detail))

        out = self._send_code()
        self.assertEqual(out["email"], self.email)
        self.assertEqual(len(self.mail_codes), 1)
        email, code = self.mail_codes[0]
        self.assertEqual(email, self.email)
        self.assertRegex(code, r"^\d{6}$")
        row = self.db.query(EmailVerificationCode).filter_by(email=self.email).one()
        self.assertNotEqual(row.code_hash, code)
        self.assertEqual(row.code_hash, auth_service._register_code_hash(self.email, code))
        self.assertIsNone(row.used_at)
        # 60 秒冷却
        with self.assertRaises(HTTPException) as cooldown:
            self._send_code()
        self.assertEqual(cooldown.exception.status_code, 429)

    def test_send_code_mail_failure_removes_row(self):
        with mock.patch.object(wp_auth, "send_register_email", return_value={"ok": False, "message": "boom"}):
            with self.assertRaises(HTTPException) as ctx:
                auth_service.send_register_code(self.db, self.email)
        self.assertEqual(ctx.exception.status_code, 503)
        self.assertEqual(self.db.query(EmailVerificationCode).filter_by(email=self.email).count(), 0)

    def test_register_success_auto_login_with_profile(self):
        self._send_code()
        code = self.mail_codes[0][1]
        with mock.patch.object(wp_auth, "create_wp_user", side_effect=self._mock_create_wp_user) as create:
            out = self._register(code)
        self.assertTrue(out["token"])
        self.assertIn("grant2", out)
        acc = out["account"]
        self.assertEqual(acc["username"], self.username)
        self.assertEqual(acc["display_name"], self.username)
        self.assertEqual(acc["email"], self.email)
        self.assertEqual(acc["points"], 25)
        self.assertTrue(acc["avatar_url"].startswith("https://"))
        self.assertEqual(acc["vip_level"], 0)
        # 传给 WP 的是明文口令，由 WordPress 自己哈希（不在 Python 侧二次哈希）
        self.assertEqual(create.call_args.args[2], "Star2026+")
        sess = self.db.query(SessionToken).filter(SessionToken.token == out["token"]).one()
        self.assertIsNone(sess.card_id)
        self.assertEqual(sess.wp_username, self.username)
        row = self.db.query(EmailVerificationCode).filter_by(email=self.email).one()
        self.assertIsNotNone(row.used_at)
        # 验证码用后即废
        with self.assertRaises(HTTPException) as again:
            self._register(code)
        self.assertEqual(again.exception.status_code, 400)

    def test_wrong_code_and_attempt_limit(self):
        self._send_code()
        code = self.mail_codes[0][1]
        wrong = "000000" if code != "000000" else "111111"
        with mock.patch.object(wp_auth, "create_wp_user", side_effect=self._mock_create_wp_user) as create:
            for _ in range(auth_service._REGISTER_CODE_MAX_ATTEMPTS):
                with self.assertRaises(HTTPException) as ctx:
                    self._register(wrong)
                self.assertEqual(ctx.exception.status_code, 400)
            create.assert_not_called()
            with self.assertRaises(HTTPException) as blocked:
                self._register(code)
        self.assertIn("次数过多", str(blocked.exception.detail))

    def test_expired_code_rejected(self):
        self._send_code()
        row = self.db.query(EmailVerificationCode).filter_by(email=self.email).one()
        row.expires_at = utcnow() - timedelta(seconds=1)
        self.db.commit()
        with self.assertRaises(HTTPException) as ctx:
            self._register(self.mail_codes[0][1])
        self.assertIn("过期", str(ctx.exception.detail))

    def test_duplicate_username_maps_to_friendly_message(self):
        self._send_code()
        code = self.mail_codes[0][1]
        with mock.patch.object(wp_auth, "create_wp_user",
                               return_value={"ok": False, "code": "username_taken"}):
            with self.assertRaises(HTTPException) as ctx:
                self._register(code)
        self.assertEqual(ctx.exception.status_code, 400)
        self.assertIn("已被注册", str(ctx.exception.detail))

    def test_register_rejects_non_account_game(self):
        bad_gid = "off_%d" % id(self)
        self.db.add(Game(game_id=bad_gid, name="免登录", enabled=True, auth_mode="off",
                         card_auth_enabled=False))
        self.db.commit()
        with self.assertRaises(HTTPException) as ctx:
            self._register("123456", gid=bad_gid)
        self.assertEqual(ctx.exception.status_code, 403)
        self.assertIn("未开启账号登录", str(ctx.exception.detail))

    def test_register_rules_match_client(self):
        self.assertEqual(auth_service.validate_register_username("a"), "用户名需要 2~18 个字")
        self.assertIn("邮箱", auth_service.validate_register_username("12345@qq.com"))
        self.assertIn("手机号", auth_service.validate_register_username("13800138000"))
        self.assertIn("6~128", auth_service.validate_register_password("star2026", "Ab1+"))
        self.assertIn("6~128", auth_service.validate_register_password("star2026", "a" * 129))
        # 对齐 WordPress 社区站：只限 6~128 位，不做复杂度/相似度/常见密码拦截
        self.assertIsNone(auth_service.validate_register_password("star2026", "al99999."))
        self.assertIsNone(auth_service.validate_register_password("star2026", "abcdef"))
        self.assertIsNone(auth_service.validate_register_password("star2026", "abc12345"))
        self.assertIsNone(auth_service.validate_register_password("star2026", "star2026"))
        self.assertIsNone(auth_service.validate_register_password("star2026", "a" * 128))
        self.assertIn("QQ 邮箱", auth_service.validate_register_email("a@163.com"))
        self.assertIn("6 位", auth_service.validate_register_code("12345"))

    def test_profile_reads_points_and_avatar_from_wp(self):
        profile = wp_auth.get_account_profile(700, "taken@qq.com")
        self.assertEqual(profile["points"], 55)
        self.assertEqual(profile["avatar_url"], "https://img.example/a.png")
        self.assertEqual(wp_auth.get_account_profile(999999, "x@qq.com")["points"], 0)


if __name__ == "__main__":
    unittest.main()
