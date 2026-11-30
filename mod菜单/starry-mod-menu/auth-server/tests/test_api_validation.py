"""422 响应脱敏回归 —— 2026-12-01。

Pydantic v2 的校验错误里带 input（请求原文）：POST /v1/auth/account-login 传超长口令时，
响应体绝不能回显口令明文，且审计留痕不能因为「处理器被覆盖」而丢失。
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest

_TMP = tempfile.mkdtemp(prefix="auth-422-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.models import AuthEvent  # noqa: E402


class ValidationRedactionTest(unittest.TestCase):
    def test_oversize_account_password_is_not_echoed(self):
        # AccountLoginRequest.password 上限 128：161 字符必然 422
        secret = "Pw-" + "A1b2c3d4" * 20
        payload = {
            "username": "someone_at_star",
            "password": secret,
            "game_id": "g_validate",
            "device_id": "dev_" + "1" * 32,
        }
        with TestClient(app) as client:
            resp = client.post("/v1/auth/account-login", json=payload)

        self.assertEqual(resp.status_code, 422, resp.text)
        # 明文口令（含片段）一律不得出现在响应体里
        self.assertNotIn(secret, resp.text)
        self.assertNotIn("A1b2c3d4", resp.text)
        body = resp.json()
        self.assertFalse(body["ok"])
        self.assertIsInstance(body["data"], list)
        self.assertTrue(body["data"], "422 应带可读的参数错误明细")
        for err in body["data"]:
            # 只回 loc/msg/type：input / ctx 必须已被剥掉
            self.assertEqual(set(err), {"loc", "msg", "type"})
            self.assertNotIn("A1b2c3d4", err["msg"])
        self.assertIn("password", " ".join(str(x) for e in body["data"] for x in e["loc"]))

    def test_sensitive_field_msg_is_invalid_others_keep_original(self):
        """敏感字段（password/card_key/token）的 msg 固定为 invalid；其它字段保留原提示。"""
        payload = {
            "username": "someone_at_star",
            "password": "Pw-" + "A1b2c3d4" * 20,
            "game_id": "g" * 80,  # 超长 → 非敏感字段，msg 要保留
            "device_id": "dev_" + "1" * 32,
        }
        with TestClient(app) as client:
            resp = client.post("/v1/auth/account-login", json=payload)
        self.assertEqual(resp.status_code, 422, resp.text)
        by_field = {e["loc"][-1]: e["msg"] for e in resp.json()["data"]}
        self.assertEqual(by_field.get("password"), "invalid")
        self.assertIn("64", by_field.get("game_id", ""), by_field)

    def test_validation_failure_still_recorded_in_audit(self):
        """两个处理器合并后，「坏请求留痕」这条审计不能被静默顶掉。"""
        def _seen() -> int:
            """留痕总量 = 落库条数 + 同键被抑制的次数（同 IP/同原因的重复走聚合，不重复落行）。"""
            db = SessionLocal()
            try:
                rows = (
                    db.query(AuthEvent)
                    .filter(AuthEvent.event_type == "request_invalid")
                    .all()
                )
                return len(rows) + sum(int(getattr(r, "suppressed", 0) or 0) for r in rows)
            finally:
                db.close()

        before = _seen()

        with TestClient(app) as client:
            client.post(
                "/v1/auth/account-login",
                json={"username": "u", "password": "x" * 400, "game_id": "g", "device_id": "d"},
            )

        self.assertGreater(_seen(), before, "422 必须仍写 request_invalid 审计事件（或被聚合计数）")


if __name__ == "__main__":
    unittest.main(verbosity=2)
