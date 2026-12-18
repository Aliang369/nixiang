"""设备日志（新）：新 mod 菜单设备列表/详情（2026-12-18）。

覆盖：管理端鉴权、presence 设备列表字段与隐私打码、identity/game/device/时间筛选、
详情（presence + native_menu_daily + 清单版本）、账号筛选与社区库异常。
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
import uuid
from datetime import timedelta
from unittest.mock import patch

_TMP = tempfile.mkdtemp(prefix="native-device-log-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.models import SessionToken  # noqa: E402
from app.native_menu_models import (  # noqa: E402
    NativeMenuDaily, NativeMenuDevice, NativeMenuFeaturePolicy, NativeMenuGame,
    NativeMenuPresence, NativeMenuVersion,
)
from app.routers import native_menu as native_menu_router  # noqa: E402
from app.services import native_menu_service as svc  # noqa: E402
from app.services import wp_auth  # noqa: E402
from app.security import create_admin_token, utcnow  # noqa: E402

DEV = "dev_" + "a" * 32
DEV2 = "dev_" + "b" * 32


def _manifest(gid: str) -> dict:
    return {
        "schemaVersion": 1, "gameId": gid, "gameName": "设备日志测试",
        "title": "设备日志测试", "subtitle": "", "versionLabel": "v1",
        "tabs": [{"id": "gameplay", "label": "游戏功能", "iconKey": "bolt",
                  "accentKey": "violet", "kicker": "", "desc": "", "subtitle": "",
                  "sections": [{"id": "main", "title": "主区", "items": [
                      {"id": "f.toggle", "type": "TOGGLE", "actionId": "act.f.toggle",
                       "label": "开关", "defaultValue": True},
                  ]}]}],
    }


class NativeMenuDeviceLogTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}

    @classmethod
    def tearDownClass(cls):
        cls.client.__exit__(None, None, None)

    def tearDown(self):
        gid = getattr(self, "_gid", None)
        if not gid:
            return
        db = SessionLocal()
        try:
            vids = [v.id for v in db.query(NativeMenuVersion.id).filter(NativeMenuVersion.game_id == gid).all()]
            if vids:
                db.query(NativeMenuDevice).filter(NativeMenuDevice.version_id.in_(vids)).delete(synchronize_session=False)
                db.query(NativeMenuFeaturePolicy).filter(NativeMenuFeaturePolicy.version_id.in_(vids)).delete(synchronize_session=False)
            db.query(NativeMenuVersion).filter(NativeMenuVersion.game_id == gid).delete(synchronize_session=False)
            db.query(NativeMenuPresence).filter(NativeMenuPresence.game_id == gid).delete(synchronize_session=False)
            db.query(NativeMenuDaily).filter(NativeMenuDaily.game_id == gid).delete(synchronize_session=False)
            db.query(NativeMenuGame).filter(NativeMenuGame.game_id == gid).delete(synchronize_session=False)
            db.commit()
        finally:
            db.close()

    def _report_game(self, gid: str, dev: str = DEV) -> dict:
        self._gid = gid
        r = self.client.post("/v1/native-menu/report", json={"device_id": dev, "manifest": _manifest(gid)})
        self.assertEqual(r.status_code, 200, r.text)
        return r.json()["data"]

    def _presence(self, gid: str, dev: str = DEV, token: str | None = None, fp: str = "") -> None:
        body = {"game_id": gid, "device_id": dev, "app_version_name": "1.1.0", "app_version_code": 2}
        if token is not None:
            body["token"] = token
        if fp:
            body["manifest_fingerprint"] = fp
        r = self.client.post("/v1/native-menu/presence", json=body)
        self.assertEqual(r.status_code, 200, r.text)

    def test_device_list_detail_and_filters(self):
        gid = "nm_devlog_%s" % uuid.uuid4().hex[:8]
        rep = self._report_game(gid)
        fp = rep["fingerprint"]
        self._presence(gid, DEV, fp=fp)

        r = self.client.get("/v1/admin/native-menu/devices", params={"game_id": gid}, headers=self.headers)
        self.assertEqual(r.status_code, 200, r.text)
        body = r.json()
        self.assertEqual(body["meta"]["total"], 1)
        self.assertGreater(body["online_window_seconds"], 0)
        row = body["data"][0]
        for field in ("game_id", "game_name", "device_id", "device_id_full", "identity",
                      "wp_user_id", "account_email", "account_username", "online",
                      "first_seen_at", "last_seen_at", "report_count",
                      "last_app_version", "last_app_version_code", "last_manifest_fingerprint"):
            self.assertIn(field, row)
        self.assertEqual(row["game_id"], gid)
        self.assertEqual(row["game_name"], "设备日志测试")
        self.assertEqual(row["device_id_full"], DEV)
        self.assertNotEqual(row["device_id"], DEV)
        self.assertTrue(row["device_id"].endswith("…"))
        self.assertEqual(row["identity"], "guest")
        self.assertTrue(row["online"])
        self.assertEqual(row["report_count"], 1)
        self.assertEqual(row["last_app_version"], "1.1.0")
        self.assertEqual(row["last_app_version_code"], 2)
        self.assertEqual(row["last_manifest_fingerprint"], fp)
        self.assertNotIn("card_id", row)
        self.assertNotIn("card_key", row)

        # 身份 / 设备号 / 游戏 / 时间筛选
        for params, want in [
            ({"game_id": gid, "identity": "guest"}, 1),
            ({"game_id": gid, "identity": "account"}, 0),
            ({"game_id": gid, "device_id": DEV}, 1),
            ({"game_id": gid, "device_id": "dev_" + "c" * 32}, 0),
            ({"game_id": gid, "from_at": (utcnow() + timedelta(hours=1)).isoformat()}, 0),
            ({"game_id": gid, "to_at": (utcnow() + timedelta(hours=1)).isoformat()}, 1),
        ]:
            rr = self.client.get("/v1/admin/native-menu/devices", params=params, headers=self.headers)
            self.assertEqual(rr.status_code, 200, rr.text)
            self.assertEqual(rr.json()["meta"]["total"], want, params)
        self.assertEqual(
            self.client.get("/v1/admin/native-menu/devices", params={"from_at": "not-a-time"}, headers=self.headers).status_code,
            400,
        )

        # 详情：presence + daily + 上报版本
        rd = self.client.get("/v1/admin/native-menu/devices/" + DEV, headers=self.headers)
        self.assertEqual(rd.status_code, 200, rd.text)
        d = rd.json()["data"]
        self.assertEqual(d["device_id_full"], DEV)
        self.assertEqual(len(d["presence"]), 1)
        self.assertEqual(d["presence"][0]["report_count"], 1)
        self.assertGreaterEqual(len(d["daily"]), 1)
        self.assertEqual(d["daily"][0]["stat_day"], utcnow().astimezone(svc._STATS_TZ).date().isoformat())
        self.assertGreaterEqual(len(d["versions"]), 1)
        v = d["versions"][0]
        self.assertEqual(v["fingerprint"], fp)
        self.assertEqual(v["device_report_count"], 1)
        self.assertEqual(v["status"], "pending")
        self.assertEqual(v["game_name"], "设备日志测试")

        self.assertEqual(self.client.get("/v1/admin/native-menu/devices/nope", headers=self.headers).status_code, 404)

    def test_device_log_requires_admin(self):
        self.assertEqual(self.client.get("/v1/admin/native-menu/devices").status_code, 401)
        self.assertEqual(self.client.get("/v1/admin/native-menu/devices/" + DEV).status_code, 401)

    def test_account_identity_filter_and_wp_lookup(self):
        gid = "nm_devlog_acct_%s" % uuid.uuid4().hex[:8]
        self._report_game(gid)
        token = "tok_" + uuid.uuid4().hex
        db = SessionLocal()
        try:
            db.add(SessionToken(token=token, wp_user_id=99001, wp_username="devlog_u",
                                game_id=gid, device_id=DEV,
                                expires_at=utcnow() + timedelta(hours=2), revoked=False))
            db.commit()
        finally:
            db.close()
        self._presence(gid, DEV, token=token)

        acct = {99001: {"id": 99001, "user_login": "devlog_u", "user_email": "devlog@example.com", "display_name": "devlog_u"}}
        with patch.object(native_menu_router.wp_auth, "find_wp_users_by_ids", return_value=acct):
            r = self.client.get("/v1/admin/native-menu/devices", params={"game_id": gid, "identity": "account"}, headers=self.headers)
            self.assertEqual(r.status_code, 200, r.text)
            self.assertEqual(r.json()["meta"]["total"], 1)
            row = r.json()["data"][0]
            self.assertEqual(row["identity"], "account")
            self.assertEqual(row["wp_user_id"], 99001)
            self.assertEqual(row["account_email"], "devlog@example.com")
            self.assertEqual(row["account_username"], "devlog_u")

        with patch.object(native_menu_router.wp_auth, "find_wp_user", side_effect=lambda login: {"id": 99001} if login == "devlog@example.com" else None):
            r = self.client.get("/v1/admin/native-menu/devices", params={"account": "devlog@example.com"}, headers=self.headers)
            self.assertEqual(r.status_code, 200, r.text)
            self.assertEqual(r.json()["meta"]["total"], 1)
            r = self.client.get("/v1/admin/native-menu/devices", params={"account": "nobody@example.com"}, headers=self.headers)
            self.assertEqual(r.status_code, 200, r.text)
            self.assertEqual(r.json()["meta"]["total"], 0)

        with patch.object(native_menu_router.wp_auth, "find_wp_user", side_effect=wp_auth.WpLookupError("down")):
            r = self.client.get("/v1/admin/native-menu/devices", params={"account": "x"}, headers=self.headers)
            self.assertEqual(r.status_code, 503)


if __name__ == "__main__":
    unittest.main(verbosity=2)
