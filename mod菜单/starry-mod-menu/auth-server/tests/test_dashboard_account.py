"""看板账号维度回归（2026-12-01）。

只跑临时 SQLite + 直接调用 admin.dashboard，不启动生产应用、不连线上。
覆盖：card / account / guest 三档按设备互斥（旧 *_card* 字段语义不变）；
同一设备在不同游戏分别有 card 行、account 行时两类都计入（按行），
但 total_online 按设备去重后不重复。
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
import uuid

_TMP = tempfile.mkdtemp(prefix="auth-dash-acct-test-")
os.environ.setdefault("DATABASE_URL", f"sqlite:///{_TMP}/t.db")
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from app.database import Base, SessionLocal, engine  # noqa: E402
from app.models import Game, OnlinePresence  # noqa: E402
from app.routers import admin as admin_router  # noqa: E402
from app.security import utcnow  # noqa: E402

Base.metadata.create_all(bind=engine)

# 形态合法设备号（dev_ + 32 位十六进制），否则会被可信口径过滤掉
DEV_CARD = "dev_" + "1" * 32
DEV_ACCT = "dev_" + "2" * 32
DEV_GUEST = "dev_" + "3" * 32
DEV_BOTH = "dev_" + "4" * 32


def _new_game(db, prefix: str, auth_mode: str = "off") -> str:
    gid = prefix + uuid.uuid4().hex[:6]
    db.add(Game(game_id=gid, name=gid, auth_mode=auth_mode))
    db.commit()
    return gid


class DashboardAccountSplitTest(unittest.TestCase):
    def setUp(self):
        self.db = SessionLocal()
        self.db.query(OnlinePresence).delete()
        self.db.commit()

    def tearDown(self):
        self.db.close()

    def _row(self, gid: str, dev: str, identity: str, **kw):
        now = utcnow()
        self.db.add(
            OnlinePresence(
                game_id=gid, device_id=dev, identity=identity,
                last_seen_at=now, created_at=now, **kw
            )
        )

    def test_three_identities_are_mutually_exclusive_per_device(self):
        gid = _new_game(self.db, "dashacct")
        self._row(gid, DEV_CARD, "card", card_id=1)
        self._row(gid, DEV_ACCT, "account", wp_user_id=7)
        self._row(gid, DEV_GUEST, "guest")
        self.db.commit()

        data = admin_router.dashboard(_={}, db=self.db)["data"]
        self.assertEqual(data["total_online"], 3)
        self.assertEqual(data["online_card"], 1)
        self.assertEqual(data["online_account"], 1)
        self.assertEqual(data["online_guest"], 1)
        self.assertEqual(data["today_active_devices"], 3)
        self.assertEqual(data["today_card_devices"], 1)
        self.assertEqual(data["today_account_devices"], 1)
        self.assertEqual(data["today_guest_devices"], 1)
        # 分游戏表也带账号列，且三档互斥
        row = [r for r in data["online_by_game"] if r["game_id"] == gid][0]
        self.assertEqual(row["online"], 3)
        self.assertEqual(row["online_card"], 1)
        self.assertEqual(row["online_account"], 1)
        self.assertEqual(row["online_guest"], 1)

    def test_same_device_card_and_account_rows_count_both_but_dedup_once(self):
        """同一设备在两款游戏分别留 card 行与 account 行：按行两类都算，总在线只算 1。"""
        gid_a = _new_game(self.db, "dashbota")
        gid_b = _new_game(self.db, "dashbotb")
        self._row(gid_a, DEV_BOTH, "card", card_id=2)
        self._row(gid_b, DEV_BOTH, "account", wp_user_id=8)
        self.db.commit()

        data = admin_router.dashboard(_={}, db=self.db)["data"]
        self.assertEqual(data["total_online"], 1, "同一设备不得被重复计入总在线")
        self.assertEqual(data["online_card"], 1)
        self.assertEqual(data["online_account"], 1)
        self.assertEqual(data["online_guest"], 0, "有认证行的设备不算游客")

    def test_guest_rows_in_account_game_are_not_counted(self):
        """2026-12-04：账号模式游戏只统计认证在线；guest 行（被顶掉的旧设备）不计入。"""
        acc = _new_game(self.db, "dashacc", auth_mode="account")
        off = _new_game(self.db, "dashoff", auth_mode="off")
        self._row(acc, DEV_ACCT, "account", wp_user_id=9)
        self._row(acc, DEV_GUEST, "guest")
        self._row(off, DEV_CARD, "guest")
        self.db.commit()

        data = admin_router.dashboard(_={}, db=self.db)["data"]
        acc_row = [r for r in data["online_by_game"] if r["game_id"] == acc][0]
        self.assertEqual(acc_row["online"], 1)
        self.assertEqual(acc_row["online_account"], 1)
        self.assertEqual(acc_row["online_guest"], 0)
        off_row = [r for r in data["online_by_game"] if r["game_id"] == off][0]
        self.assertEqual(off_row["online_guest"], 1)
        self.assertEqual(data["total_online"], 2)
        self.assertEqual(data["online_guest"], 1)


if __name__ == "__main__":
    unittest.main()
