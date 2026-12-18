"""新 mod 菜单数据上报/新看板：只有游客与账号两态（2026-12-18）。

覆盖：presence 上报（游客/账号/无效 token/无效 device/未知游戏）、账号 token 校验、
当日/7日/30日/历史活跃（日报表）、在线窗口、旧 online_presence 零写入、管理端鉴权。
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
import uuid
from datetime import timedelta

_TMP = tempfile.mkdtemp(prefix="native-presence-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.models import OnlinePresence, SessionToken  # noqa: E402
from app.native_menu_models import NativeMenuDaily, NativeMenuPresence  # noqa: E402
from app.security import create_admin_token, utcnow  # noqa: E402
from app.services import native_menu_service as svc  # noqa: E402


def _manifest(gid: str) -> dict:
    return {
        "schemaVersion": 1, "gameId": gid, "gameName": "presence 测试",
        "title": "presence 测试", "subtitle": "", "versionLabel": "v1",
        "tabs": [{"id": "gameplay", "label": "游戏功能", "iconKey": "bolt",
                  "accentKey": "violet", "kicker": "", "desc": "", "subtitle": "",
                  "sections": [{"id": "main", "title": "主区", "items": [
                      {"id": "f.toggle", "type": "TOGGLE", "actionId": "act.f.toggle",
                       "label": "开关", "defaultValue": True},
                  ]}]}],
    }


DEV = "dev_" + "9" * 32
DEV2 = "dev_" + "8" * 32


class NativeMenuPresenceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}

    @classmethod
    def tearDownClass(cls):
        cls.client.__exit__(None, None, None)

    def setUp(self):
        db = SessionLocal()
        try:
            db.query(NativeMenuDaily).delete(synchronize_session=False)
            db.query(NativeMenuPresence).delete(synchronize_session=False)
            db.commit()
        finally:
            db.close()

    def _report_game(self, gid):
        r = self.client.post("/v1/native-menu/report",
                             json={"device_id": DEV, "manifest": _manifest(gid)})
        self.assertEqual(r.status_code, 200, r.text)

    def _dashboard(self):
        r = self.client.get("/v1/admin/native-menu/dashboard", headers=self.headers)
        self.assertEqual(r.status_code, 200, r.text)
        return r.json()["data"]

    def test_presence_guest_account_switch_and_dashboard(self):
        gid = "nm_pres_%d" % id(self)
        self._report_game(gid)

        # 未登录 -> 游客
        r = self.client.post("/v1/native-menu/presence",
                             json={"game_id": gid, "device_id": DEV})
        self.assertEqual(r.status_code, 200, r.text)
        self.assertEqual(r.json()["data"]["identity"], "guest")
        self.assertTrue(r.json()["data"]["counted"])
        d = self._dashboard()
        self.assertEqual((d["total_online"], d["online_account"], d["online_guest"]), (1, 0, 1))
        self.assertEqual(d["today_active_devices"], 1)

        # 合法账号会话 token（同游戏同设备） -> 账号
        token = "tok_" + uuid.uuid4().hex
        db = SessionLocal()
        try:
            db.add(SessionToken(token=token, wp_user_id=88001, wp_username="presence_u",
                                game_id=gid, device_id=DEV,
                                expires_at=utcnow() + timedelta(hours=2), revoked=False))
            db.commit()
        finally:
            db.close()
        r = self.client.post("/v1/native-menu/presence",
                             json={"game_id": gid, "device_id": DEV, "token": token})
        self.assertEqual(r.json()["data"]["identity"], "account")
        d = self._dashboard()
        self.assertEqual((d["total_online"], d["online_account"], d["online_guest"]), (1, 1, 0))
        self.assertEqual((d["today_active_devices"], d["today_account_devices"], d["today_guest_devices"]),
                         (1, 1, 0))
        row = next(x for x in d["online_by_game"] if x["game_id"] == gid)
        self.assertEqual((row["online"], row["online_account"], row["online_guest"]), (1, 1, 0))

        # 同设备换回无 token -> 回到游客（不能残留账号）
        self.client.post("/v1/native-menu/presence", json={"game_id": gid, "device_id": DEV})
        d = self._dashboard()
        self.assertEqual((d["online_account"], d["online_guest"]), (0, 1))

        # 错误 token / 其他设备 token 都只算游客
        self.client.post("/v1/native-menu/presence",
                         json={"game_id": gid, "device_id": DEV, "token": "bogus"})
        self.assertEqual(self._dashboard()["online_account"], 0)
        # 第二台设备为游客
        self.client.post("/v1/native-menu/presence", json={"game_id": gid, "device_id": DEV2})
        d = self._dashboard()
        self.assertEqual((d["total_online"], d["online_guest"]), (2, 2))

        # 非法 device_id 400，未知游戏 counted=false 不写
        bad = self.client.post("/v1/native-menu/presence",
                               json={"game_id": gid, "device_id": "not-a-device"})
        self.assertEqual(bad.status_code, 400, bad.text)
        unknown = self.client.post("/v1/native-menu/presence",
                                   json={"game_id": "no_such_game_xx", "device_id": DEV})
        self.assertEqual(unknown.status_code, 200)
        self.assertFalse(unknown.json()["data"]["counted"])

        # 旧 online_presence 零写入；新表有行
        db = SessionLocal()
        try:
            self.assertEqual(db.query(OnlinePresence).filter(OnlinePresence.game_id == gid).count(), 0)
            self.assertGreaterEqual(db.query(NativeMenuPresence).filter(NativeMenuPresence.game_id == gid).count(), 2)
            self.assertGreaterEqual(db.query(NativeMenuDaily).filter(NativeMenuDaily.game_id == gid).count(), 2)
        finally:
            db.close()

    def test_dashboard_requires_admin(self):
        self.assertEqual(self.client.get("/v1/admin/native-menu/dashboard").status_code, 401)

    def test_daily_ledger_period_sets(self):
        gid = "nm_presday_%d" % id(self)
        self._report_game(gid)
        now = utcnow()
        today = now.astimezone(svc._STATS_TZ).date()
        rows = [
            (today, DEV, "account"),
            (today, DEV2, "guest"),
            (today - timedelta(days=3), "dev_" + "1" * 32, "guest"),
            (today - timedelta(days=10), "dev_" + "2" * 32, "account"),
            (today - timedelta(days=40), "dev_" + "3" * 32, "guest"),
        ]
        db = SessionLocal()
        try:
            for day, dev, ident in rows:
                db.add(NativeMenuDaily(stat_day=day.isoformat(), game_id=gid, device_id=dev,
                                       identity=ident, first_seen_at=now, last_seen_at=now,
                                       report_count=1))
            db.commit()
        finally:
            db.close()
        d = self._dashboard()
        self.assertEqual(d["today_active_devices"], 2)
        self.assertEqual(d["d7_active_devices"], 3)
        self.assertEqual(d["d30_active_devices"], 4)
        self.assertEqual(d["all_active_devices"], 5)
        self.assertEqual(d["today_account_devices"], 1)
        self.assertEqual(d["d7_account_devices"], 1)
        self.assertEqual(d["d30_account_devices"], 2)
        self.assertEqual(d["all_account_devices"], 2)
        # 日报表不改变当前在线（没有 presence 行）
        self.assertEqual(d["total_online"], 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
