"""新 mod 菜单开屏 Toast：GET /v1/native-menu/startup-toasts 与旧 bootstrap 同源（2026-12-18）。

覆盖：只取 enabled + global/game + startup_* 键；按 sort_order/id 排序；与 build_bootstrap 的 startup_toasts 一致。
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
import uuid

_TMP = tempfile.mkdtemp(prefix="native-toast-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.models import ToastMessage  # noqa: E402
from app.services.auth_service import build_bootstrap  # noqa: E402


class NativeMenuStartupToastTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()

    @classmethod
    def tearDownClass(cls):
        cls.client.__exit__(None, None, None)

    def setUp(self):
        self.gid = "nm_toast_%s" % uuid.uuid4().hex[:8]
        db = SessionLocal()
        try:
            for scope, game_id, key, content, order, enabled in [
                ("global", None, "startup_ntoast_g1", "全局一", 20, True),
                ("game", self.gid, "startup_ntoast_g2", "本游戏", 10, True),
                ("game", "some_other_game_x", "startup_ntoast_other", "别的游戏", 1, True),
                ("global", None, "startup_ntoast_off", "停用", 1, False),
                ("global", None, "login_success_ntoast", "非开屏", 1, True),
            ]:
                db.add(ToastMessage(scope=scope, game_id=game_id, toast_key=key,
                                    content=content, toast_type="info",
                                    enabled=enabled, sort_order=order))
            db.commit()
        finally:
            db.close()

    def tearDown(self):
        db = SessionLocal()
        try:
            db.query(ToastMessage).filter(ToastMessage.toast_key.like("%ntoast%")).delete(synchronize_session=False)
            db.commit()
        finally:
            db.close()

    def test_startup_toasts_are_shared_with_old_bootstrap(self):
        r = self.client.get("/v1/native-menu/startup-toasts", params={"game_id": self.gid})
        self.assertEqual(r.status_code, 200, r.text)
        data = r.json()["data"]
        self.assertEqual(data["game_id"], self.gid)
        toasts = data["startup_toasts"]
        self.assertEqual([t["content"] for t in toasts], ["本游戏", "全局一"])
        self.assertTrue(all(set(t.keys()) == {"id", "content", "type"} for t in toasts))

        db = SessionLocal()
        try:
            boot = build_bootstrap(db, self.gid)
            self.assertEqual(boot["startup_toasts"], toasts)
        finally:
            db.close()

    def test_startup_toasts_route_needs_game_id(self):
        self.assertEqual(self.client.get("/v1/native-menu/startup-toasts").status_code, 422)


if __name__ == "__main__":
    unittest.main(verbosity=2)
