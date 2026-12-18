"""老 SQLite 库结构迁移回归 —— 2026-12-01。

覆盖：
- session_tokens.card_id 原本 NOT NULL（老库）时，ensure_schema 走标准表重建把它放开，
  老行保留、索引重建，之后能写入「无卡密」的账号会话
- wp_user_id 三个维度索引的幂等守卫（sqlite_master 先查后建；缺列不建）
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
from unittest import mock

_TMP = tempfile.mkdtemp(prefix="auth-schema-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from sqlalchemy import create_engine, text  # noqa: E402
from sqlalchemy.orm import sessionmaker  # noqa: E402

from app import main as main_module  # noqa: E402
from app.database import Base  # noqa: E402
from app.models import Game, SessionToken, card_auth_enabled_case  # noqa: E402
from app.security import utcnow  # noqa: E402

DEV = "dev_" + "4" * 32
WP_UID = 5920001


class LegacySqliteMigrationTest(unittest.TestCase):
    def setUp(self):
        self.path = os.path.join(_TMP, "legacy_%s.db" % id(self))
        self.engine = create_engine("sqlite:///%s" % self.path, future=True)
        Base.metadata.create_all(self.engine)
        with self.engine.begin() as conn:
            # 退回老库形态：card_id NOT NULL、没有 wp_* 列
            conn.execute(text("DROP TABLE session_tokens"))
            conn.execute(
                text(
                    "CREATE TABLE session_tokens ("
                    " id INTEGER NOT NULL PRIMARY KEY,"
                    " token VARCHAR(128) NOT NULL,"
                    " card_id INTEGER NOT NULL,"
                    " game_id VARCHAR(64) NOT NULL,"
                    " device_id VARCHAR(128) NOT NULL,"
                    " expires_at DATETIME NOT NULL,"
                    " last_seen_at DATETIME,"
                    " created_at DATETIME,"
                    " revoked BOOLEAN)"
                )
            )
            conn.execute(
                text("CREATE UNIQUE INDEX ix_session_tokens_token ON session_tokens (token)")
            )
            conn.execute(
                text("CREATE INDEX ix_session_tokens_card_id ON session_tokens (card_id)")
            )
            conn.execute(
                text(
                    "INSERT INTO session_tokens "
                    "(token, card_id, game_id, device_id, expires_at, revoked) "
                    "VALUES ('legacy-token', 7, 'g_old', :dev, '2026-12-01 00:00:00', 0)"
                ),
                {"dev": DEV},
            )
            # 账号索引先删掉：验证「先查 sqlite_master 再建」的幂等守卫确实会补建
            conn.execute(text("DROP INDEX IF EXISTS ix_online_presence_wp_user_id"))
            conn.execute(text("DROP INDEX IF EXISTS ix_auth_events_wp_user_id"))
        self.Session = sessionmaker(bind=self.engine, future=True)

    def _run_ensure_schema(self):
        # ensure_schema 用的是模块级 engine，测试里换成临时库
        with mock.patch.object(main_module, "engine", self.engine):
            main_module.ensure_schema()

    def test_card_id_relaxed_and_account_session_writable(self):
        self._run_ensure_schema()
        with self.engine.begin() as conn:
            cols = {
                str(r[1]): r
                for r in conn.execute(text("PRAGMA table_info(session_tokens)")).fetchall()
            }
            self.assertIn("card_id", cols)
            self.assertEqual(int(cols["card_id"][3] or 0), 0, "card_id 应已放开非空")
            self.assertIn("wp_user_id", cols)
            self.assertIn("wp_username", cols)
            # 老数据仍在，且原值不变
            row = conn.execute(
                text("SELECT card_id FROM session_tokens WHERE token = 'legacy-token'")
            ).fetchone()
            self.assertIsNotNone(row, "表重建不得丢老行")
            self.assertEqual(row[0], 7)
            # 索引重建（原索引随旧表消失，必须补回）
            idx = {
                str(r[0])
                for r in conn.execute(
                    text("SELECT name FROM sqlite_master WHERE type='index'")
                ).fetchall()
            }
            self.assertIn("ix_session_tokens_token", idx)
            self.assertIn("ix_session_tokens_card_id", idx)

        # 账号会话（card_id 为空）必须能写进去
        db = self.Session()
        try:
            db.add(
                SessionToken(
                    token="acct-token",
                    card_id=None,
                    wp_user_id=WP_UID,
                    wp_username="legacy_user",
                    game_id="g_acc",
                    device_id=DEV,
                    expires_at=utcnow(),
                )
            )
            db.commit()
            got = db.query(SessionToken).filter(SessionToken.token == "acct-token").one()
            self.assertIsNone(got.card_id)
            self.assertEqual(got.wp_user_id, WP_UID)
        finally:
            db.close()

    def test_native_menu_games_auth_mode_backfilled_for_legacy_table(self):
        """2026-12-18：老库 native_menu_games 没有 auth_mode，ensure_schema 补列，老行默认免登录。"""
        with self.engine.begin() as conn:
            conn.execute(text("DROP TABLE native_menu_games"))
            conn.execute(text(
                "CREATE TABLE native_menu_games ("
                " id INTEGER NOT NULL PRIMARY KEY,"
                " game_id VARCHAR(64) NOT NULL,"
                " name VARCHAR(128) NOT NULL,"
                " enabled BOOLEAN NOT NULL DEFAULT 1,"
                " created_at DATETIME,"
                " updated_at DATETIME,"
                " last_reported_at DATETIME)"
            ))
            conn.execute(text(
                "INSERT INTO native_menu_games (game_id, name, enabled) VALUES ('g_legacy', '旧游戏', 1)"
            ))
        self._run_ensure_schema()
        with self.engine.begin() as conn:
            cols = {
                str(r[1])
                for r in conn.execute(text("PRAGMA table_info(native_menu_games)")).fetchall()
            }
            self.assertIn("auth_mode", cols, "老库应补出 auth_mode 列")
            row = conn.execute(
                text("SELECT auth_mode FROM native_menu_games WHERE game_id = 'g_legacy'")
            ).fetchone()
            self.assertEqual(row[0], "off", "老行默认免登录")
        self._run_ensure_schema()

    def test_native_menu_policy_unlock_columns_added_for_legacy_table(self):
        """2026-12-18：老库 native_menu_feature_policies 没有解锁列，ensure_schema 补列，旧行默认免费。"""
        with self.engine.begin() as conn:
            conn.execute(text("DROP TABLE native_menu_feature_policies"))
            conn.execute(text(
                "CREATE TABLE native_menu_feature_policies ("
                " id INTEGER NOT NULL PRIMARY KEY,"
                " version_id INTEGER NOT NULL,"
                " feature_key VARCHAR(128) NOT NULL,"
                " allowed BOOLEAN NOT NULL DEFAULT 0,"
                " updated_at DATETIME)"
            ))
            conn.execute(text(
                "INSERT INTO native_menu_feature_policies (version_id, feature_key, allowed)"
                " VALUES (1, 'f.old', 1)"
            ))
        self._run_ensure_schema()
        with self.engine.begin() as conn:
            cols = {
                str(r[1])
                for r in conn.execute(text("PRAGMA table_info(native_menu_feature_policies)")).fetchall()
            }
            for col in ("unlock_type", "vip_level", "points_cost", "points_mode"):
                self.assertIn(col, cols, "老库应补出 %s 列" % col)
            row = conn.execute(text(
                "SELECT unlock_type, vip_level, points_cost, points_mode"
                " FROM native_menu_feature_policies WHERE feature_key = 'f.old'"
            )).fetchone()
            self.assertEqual(tuple(row), ("free", 0, 0, ""), "旧行默认免费解锁")
        self._run_ensure_schema()

    def test_account_indexes_created_once(self):
        self._run_ensure_schema()
        with self.engine.begin() as conn:
            names = {
                str(r[0])
                for r in conn.execute(
                    text("SELECT name FROM sqlite_master WHERE type='index'")
                ).fetchall()
            }
        for expected in (
            "ix_session_tokens_wp_user_id",
            "ix_online_presence_wp_user_id",
            "ix_auth_events_wp_user_id",
        ):
            self.assertIn(expected, names, "账号维度索引缺失：%s" % expected)

        # 再跑一次：幂等（不重建表、不重复建索引，也不报错）
        self._run_ensure_schema()
        with self.engine.begin() as conn:
            again = {
                str(r[0])
                for r in conn.execute(
                    text("SELECT name FROM sqlite_master WHERE type='index'")
                ).fetchall()
            }
        self.assertEqual(names, again)


class CardAuthEnabledBulkUpdateTest(unittest.TestCase):
    """G7：card_auth_enabled 是派生字段 —— bulk update 不许直接写，必须走 CASE。

    SQLAlchemy 2.0.40 实测：hybrid 的 setter 不会参与 bulk update，布尔会被直接写进
    auth_mode 变成 '0'/'1' 脏值；CASE 表达式塞进 hybrid expression 又会编译成
    SET CASE ... = ?（语法错误）。所以派生字段改成普通 property + _DerivedProperty 守卫，
    批量写只留 card_auth_enabled_case() 这一条路。
    """

    def setUp(self):
        self.path = os.path.join(_TMP, "bulk_%s.db" % id(self))
        self.engine = create_engine("sqlite:///%s" % self.path, future=True)
        Base.metadata.create_all(self.engine)
        self.Session = sessionmaker(bind=self.engine, future=True)
        db = self.Session()
        try:
            db.add(Game(game_id="g_acct", name="acct", auth_mode="account"))
            db.add(Game(game_id="g_open", name="open", auth_mode="off"))
            db.add(Game(game_id="g_card", name="card", auth_mode="card"))
            db.commit()
        finally:
            db.close()

    def _modes(self):
        with self.engine.begin() as conn:
            return dict(
                conn.execute(text("SELECT game_id, auth_mode FROM games")).fetchall()
            )

    def _apply(self, game_id, value):
        db = self.Session()
        try:
            db.query(Game).filter(Game.game_id == game_id).update(
                {Game.auth_mode: card_auth_enabled_case(value)},
                synchronize_session=False,
            )
            db.commit()
        finally:
            db.close()

    def test_bulk_update_of_derived_field_is_rejected(self):
        """db.query(Game).update({"card_auth_enabled": True}) 必须当场失败，且不写脏值。"""
        db = self.Session()
        try:
            with self.assertRaises(TypeError) as ctx:
                db.query(Game).filter(Game.game_id == "g_acct").update(
                    {"card_auth_enabled": True}
                )
        finally:
            db.rollback()
            db.close()
        self.assertIn("card_auth_enabled_case", str(ctx.exception))
        self.assertEqual(
            self._modes(),
            {"g_acct": "account", "g_open": "off", "g_card": "card"},
            "派生字段被 bulk update 后 auth_mode 不得变成 0/1",
        )

    def test_case_expression_keeps_three_state(self):
        """CASE 版本与 setter 同语义：True→card；False 只在 card 时降级 off。"""
        self._apply("g_acct", True)
        self.assertEqual(self._modes()["g_acct"], "card")
        self._apply("g_acct", False)
        self.assertEqual(self._modes()["g_acct"], "off")
        self._apply("g_open", False)  # 本来就不是 card：保持不动
        self.assertEqual(self._modes()["g_open"], "off")
        self._apply("g_card", False)
        self.assertEqual(self._modes()["g_card"], "off")
        # account 不会被 False 误伤：先置 card 再撤销
        self._apply("g_acct", True)
        self.assertEqual(self._modes()["g_acct"], "card")
        for mode in self._modes().values():
            self.assertIn(mode, ("off", "card", "account"), "auth_mode 只能落三态，不能是 0/1 字符串")

    def test_case_expression_compiles_to_case_on_auth_mode(self):
        """SQL 形态：SET auth_mode = CASE ...；不得写到历史列 card_auth_enabled。"""
        stmt = (
            Game.__table__.update()
            .where(Game.game_id == "g_acct")
            .values(auth_mode=card_auth_enabled_case(True))
        )
        sql = str(stmt.compile(self.engine))
        self.assertIn("CASE WHEN", sql.upper())
        self.assertIn("auth_mode", sql)
        self.assertNotIn("SET card_auth_enabled", sql.upper())

    def test_orm_setter_still_works(self):
        """ORM 对象赋值仍走 setter（后台/测试构造函数的正常路径）。"""
        db = self.Session()
        try:
            g = Game(game_id="g_new", name="new", card_auth_enabled=True)
            db.add(g)
            db.commit()
            self.assertEqual(g.auth_mode, "card")
            self.assertTrue(g.card_auth_enabled)
            g.card_auth_enabled = False
            self.assertEqual(g.auth_mode, "off")
        finally:
            db.close()


class LegacyCardAuthColumnTest(unittest.TestCase):
    """games.card_auth_enabled 自 2026-12-01 起只是遗留列。

    权威语义在 auth_mode；ORM 必须保持「可空且无默认值」，否则：
      · ORM 写成 NOT NULL ⇒ 新建游戏时被塞 None，老库（NOT NULL 无默认）直接 1048；
      · ORM 写 default=False ⇒ 又把派生字段变成权威源，与 auth_mode 口径打架。
    老库列约束的放开在 app/main.py::ensure_schema 的 mysql 分支完成。
    """

    def test_legacy_column_is_nullable_and_defaultless(self):
        col = Game.__table__.c["card_auth_enabled"]
        self.assertTrue(
            col.nullable,
            "games.card_auth_enabled 必须声明可空（遗留列，语义在 auth_mode）",
        )
        self.assertIsNone(
            col.default, "遗留列不得设默认值：会给新建游戏塞 False，反而变成权威源"
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
