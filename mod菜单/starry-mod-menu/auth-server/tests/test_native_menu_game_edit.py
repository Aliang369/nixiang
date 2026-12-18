"""游戏列表（新）编辑游戏 / 下载渠道 / 游戏渠道 / 请求更新开关接口（2026-12-18）。"""
from __future__ import annotations

import json
import os
import sys
import tempfile
import unittest

_TMP = tempfile.mkdtemp(prefix="native-game-edit-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.native_menu_models import NativeMenuGame  # noqa: E402
from app.security import create_admin_token, utcnow  # noqa: E402

GAME_ID = "edit_game_test"


class NativeMenuGameEditTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}
        db = SessionLocal()
        try:
            old = db.query(NativeMenuGame).filter(NativeMenuGame.game_id == GAME_ID).first()
            if old is not None:
                db.delete(old)
                db.commit()
            db.add(NativeMenuGame(game_id=GAME_ID, name="编辑测试", enabled=True, auth_mode="off",
                                 channels_json="[]", request_updates_enabled=True,
                                 created_at=utcnow(), last_reported_at=utcnow()))
            db.commit()
        finally:
            db.close()

    @classmethod
    def tearDownClass(cls):
        db = SessionLocal()
        try:
            db.query(NativeMenuGame).filter(NativeMenuGame.game_id == GAME_ID).delete(synchronize_session=False)
            db.commit()
        finally:
            db.close()
        cls.client.__exit__(None, None, None)

    def test_list_detail_and_update_all_tabs(self):
        # 列表带新字段
        r = self.client.get("/v1/admin/native-menu/games", headers=self.headers,
                            params={"state": "all", "q": GAME_ID})
        self.assertEqual(r.status_code, 200, r.text)
        row = next(x for x in r.json()["data"] if x["game_id"] == GAME_ID)
        self.assertEqual(row["name"], "编辑测试")
        self.assertEqual(row["channels"], [])
        self.assertTrue(row["request_updates_enabled"])
        # 详情
        d = self.client.get(f"/v1/admin/native-menu/games/{GAME_ID}", headers=self.headers)
        self.assertEqual(d.status_code, 200, d.text)
        self.assertEqual(d.json()["data"]["game_id"], GAME_ID)
        # 保存：基础信息 + 下载渠道 + 游戏渠道
        downloads = json.dumps([{"name": "百度网盘", "url": "https://pan.example.com/a"}], ensure_ascii=False)
        r2 = self.client.patch(f"/v1/admin/native-menu/games/{GAME_ID}", headers=self.headers, json={
            "name": "新的游戏名", "auth_mode": "account", "enabled": False,
            "download_url": downloads, "channels": ["TapTap", "B站", "自定义渠道"],
            "request_updates_enabled": False,
        })
        self.assertEqual(r2.status_code, 200, r2.text)
        data = r2.json()["data"]
        self.assertEqual(data["name"], "新的游戏名")
        self.assertEqual(data["auth_mode"], "account")
        self.assertFalse(data["enabled"])
        self.assertEqual(data["channels"], ["TapTap", "B站", "自定义渠道"])
        self.assertFalse(data["request_updates_enabled"])
        self.assertIn("百度网盘", data["download_url"])
        # 再次读取保持一致
        d2 = self.client.get(f"/v1/admin/native-menu/games/{GAME_ID}", headers=self.headers)
        self.assertEqual(d2.json()["data"]["channels"], ["TapTap", "B站", "自定义渠道"])
        self.assertFalse(d2.json()["data"]["request_updates_enabled"])

    def test_request_updates_toggle_endpoint(self):
        r = self.client.post(f"/v1/admin/native-menu/games/{GAME_ID}/request-updates",
                             headers=self.headers, json={"enabled": True})
        self.assertEqual(r.status_code, 200, r.text)
        self.assertTrue(r.json()["data"]["request_updates_enabled"])
        r2 = self.client.post(f"/v1/admin/native-menu/games/{GAME_ID}/request-updates",
                              headers=self.headers, json={"enabled": False})
        self.assertEqual(r2.status_code, 200, r2.text)
        self.assertFalse(r2.json()["data"]["request_updates_enabled"])

    def test_validation_and_not_found(self):
        r = self.client.patch(f"/v1/admin/native-menu/games/{GAME_ID}", headers=self.headers,
                              json={"name": "  "})
        self.assertEqual(r.status_code, 400)
        r2 = self.client.patch(f"/v1/admin/native-menu/games/{GAME_ID}", headers=self.headers,
                               json={"channels": ["c%d" % i for i in range(13)]})
        self.assertEqual(r2.status_code, 400)
        r3 = self.client.patch(f"/v1/admin/native-menu/games/{GAME_ID}", headers=self.headers,
                               json={"download_url": "[not-json"})
        self.assertEqual(r3.status_code, 400)
        r4 = self.client.get("/v1/admin/native-menu/games/no_such_game", headers=self.headers)
        self.assertEqual(r4.status_code, 404)


if __name__ == "__main__":
    unittest.main()
