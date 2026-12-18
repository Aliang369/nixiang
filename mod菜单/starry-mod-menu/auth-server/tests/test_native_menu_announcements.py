"""远程公告（新）：后台 CRUD + 客户端按服务器时间筛选（2026-12-18）。"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
from datetime import timedelta

_TMP = tempfile.mkdtemp(prefix="native-ann-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.native_menu_models import NativeMenuAnnouncement  # noqa: E402
from app.security import create_admin_token, utcnow  # noqa: E402

GID = "ann_game_a"
OTHER = "ann_game_b"


class NativeMenuAnnouncementTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}

    @classmethod
    def tearDownClass(cls):
        cls._cleanup()
        cls.client.__exit__(None, None, None)

    @staticmethod
    def _cleanup():
        db = SessionLocal()
        try:
            db.query(NativeMenuAnnouncement).delete(synchronize_session=False)
            db.commit()
        finally:
            db.close()

    def setUp(self):
        self._cleanup()

    def tearDown(self):
        self._cleanup()

    def _post(self, **kw):
        body = {
            "scope": "global",
            "game_id": None,
            "title": "标题",
            "content": "内容",
            "enabled": True,
            "sort_order": 0,
            "popup_mode": "every_open",
            "countdown_seconds": 0,
        }
        body.update(kw)
        return self.client.post("/v1/admin/native-menu/announcements", headers=self.headers, json=body)

    def test_admin_crud_and_validation(self):
        self.assertEqual(self.client.get("/v1/admin/native-menu/announcements").status_code, 401)
        self.assertEqual(self.client.post("/v1/admin/native-menu/announcements", json={}).status_code, 401)

        bad = self._post(scope="game", game_id=None)
        self.assertEqual(bad.status_code, 400)

        now = utcnow()
        bad = self._post(start_at=(now + timedelta(hours=1)).isoformat(),
                         end_at=(now - timedelta(hours=1)).isoformat())
        self.assertEqual(bad.status_code, 400)

        bad = self._post(countdown_seconds=-1)
        self.assertEqual(bad.status_code, 422)

        r = self._post(scope="game", game_id=GID, title="  维护通知  ", content="  今晚维护  ",
                       sort_order=5, popup_mode="once_device", countdown_seconds=5)
        self.assertEqual(r.status_code, 200, r.text)
        a = r.json()["data"]
        self.assertEqual(a["title"], "维护通知")
        self.assertEqual(a["content"], "今晚维护")
        self.assertEqual(a["scope"], "game")
        self.assertEqual(a["game_id"], GID)
        self.assertEqual(a["sort_order"], 5)
        self.assertEqual(a["popup_mode"], "once_device")
        self.assertEqual(a["countdown_seconds"], 5)

        # 列表筛选
        rl = self.client.get("/v1/admin/native-menu/announcements", headers=self.headers,
                             params={"q": "维护", "scope": "game", "game_id": GID, "enabled": "true"})
        self.assertEqual(rl.status_code, 200, rl.text)
        self.assertEqual([x["id"] for x in rl.json()["data"]], [a["id"]])
        self.assertIn("server_time", rl.json())

        # PATCH：倒计时/范围切换（全局清空 game_id）
        rp = self.client.patch("/v1/admin/native-menu/announcements/%d" % a["id"], headers=self.headers,
                               json={"scope": "global", "countdown_seconds": 0, "enabled": False})
        self.assertEqual(rp.status_code, 200, rp.text)
        u = rp.json()["data"]
        self.assertEqual(u["scope"], "global")
        self.assertIsNone(u["game_id"])
        self.assertEqual(u["countdown_seconds"], 0)
        self.assertFalse(u["enabled"])

        # 改回单游戏但不给 game_id -> 400
        rp2 = self.client.patch("/v1/admin/native-menu/announcements/%d" % a["id"], headers=self.headers,
                                json={"scope": "game"})
        self.assertEqual(rp2.status_code, 400)

        rp3 = self.client.patch("/v1/admin/native-menu/announcements/%d" % a["id"], headers=self.headers,
                                json={"title": "   "})
        self.assertEqual(rp3.status_code, 400)

        self.assertEqual(self.client.delete("/v1/admin/native-menu/announcements/%d" % a["id"],
                                            headers=self.headers).status_code, 200)
        self.assertEqual(self.client.delete("/v1/admin/native-menu/announcements/%d" % a["id"],
                                            headers=self.headers).status_code, 404)

    def test_client_endpoint_filters_by_server_time_scope_and_order(self):
        now = utcnow()
        # 生效：全局 sort=1、本游戏 sort=5；停用/未开始/已结束/其他游戏都不该下发
        r1 = self._post(title="全局一", content="g1", scope="global", sort_order=1, countdown_seconds=0)
        r2 = self._post(title="本游戏", content="a1", scope="game", game_id=GID, sort_order=5,
                        popup_mode="once_device", countdown_seconds=5)
        self._post(title="其他游戏", content="other", scope="game", game_id=OTHER, sort_order=0)
        self._post(title="停用", content="off", scope="global", sort_order=0, enabled=False)
        self._post(title="未开始", content="future", scope="global", sort_order=0,
                   start_at=(now + timedelta(hours=1)).isoformat())
        self._post(title="已结束", content="past", scope="global", sort_order=0,
                   end_at=(now - timedelta(seconds=1)).isoformat())
        self._post(title="已开始未结束", content="window", scope="global", sort_order=2,
                   start_at=(now - timedelta(minutes=1)).isoformat(),
                   end_at=(now + timedelta(hours=1)).isoformat())

        r = self.client.get("/v1/native-menu/announcements", params={"game_id": GID})
        self.assertEqual(r.status_code, 200, r.text)
        data = r.json()["data"]
        self.assertEqual(data["game_id"], GID)
        self.assertIn("server_time", data)
        anns = data["announcements"]
        self.assertEqual([a["title"] for a in anns], ["全局一", "已开始未结束", "本游戏"])
        self.assertEqual(anns[2]["countdown_seconds"], 5)
        self.assertEqual(anns[2]["popup_mode"], "once_device")
        self.assertEqual(anns[0]["countdown_seconds"], 0)
        self.assertEqual(anns[0]["popup_mode"], "every_open")
        self.assertTrue(all(set(a.keys()) == {
            "id", "title", "content", "popup_mode", "countdown_seconds", "sort_order"
        } for a in anns))

        # 其他游戏只看到全局 + 自己
        ro = self.client.get("/v1/native-menu/announcements", params={"game_id": OTHER})
        self.assertEqual([a["title"] for a in ro.json()["data"]["announcements"]],
                         ["其他游戏", "全局一", "已开始未结束"])
        # 缺 game_id -> 422
        self.assertEqual(self.client.get("/v1/native-menu/announcements").status_code, 422)

        # 隔离：新公告不会混进旧 build_bootstrap 的 announcements
        from app.services.auth_service import build_bootstrap
        db = SessionLocal()
        try:
            boot = build_bootstrap(db, GID)
            old_titles = {a.get("title") for a in boot["announcements"]}
            for title in ("全局一", "已开始未结束", "本游戏"):
                self.assertNotIn(title, old_titles, "新公告不得混入旧 /v1/bootstrap 公告")
        finally:
            db.close()

    def test_not_served_when_scope_changed_or_disabled(self):
        r = self._post(title="T", content="C", scope="game", game_id=GID)
        aid = r.json()["data"]["id"]
        self.assertEqual(len(self.client.get("/v1/native-menu/announcements",
                                            params={"game_id": GID}).json()["data"]["announcements"]), 1)
        self.client.patch("/v1/admin/native-menu/announcements/%d" % aid, headers=self.headers,
                          json={"enabled": False})
        self.assertEqual(len(self.client.get("/v1/native-menu/announcements",
                                            params={"game_id": GID}).json()["data"]["announcements"]), 0)
        self.client.patch("/v1/admin/native-menu/announcements/%d" % aid, headers=self.headers,
                          json={"enabled": True, "scope": "global"})
        self.assertEqual(self.client.get("/v1/native-menu/announcements",
                                        params={"game_id": GID}).status_code, 200)
        self.assertEqual(len(self.client.get("/v1/native-menu/announcements",
                                            params={"game_id": OTHER}).json()["data"]["announcements"]), 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
