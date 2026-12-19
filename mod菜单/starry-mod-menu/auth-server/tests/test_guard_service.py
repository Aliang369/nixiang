"""菜单核心防御（Guard）：核心登记、握手、请求签名、响应加密、撤销/重放（2026-12-18）。"""
from __future__ import annotations

import base64
import hashlib
import hmac
import json
import os
import sys
import tempfile
import time
import unittest

_TMP = tempfile.mkdtemp(prefix="auth-guard-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey  # noqa: E402
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat  # noqa: E402
from fastapi.testclient import TestClient  # noqa: E402

from app.config import get_settings  # noqa: E402
from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.models import SiteSetting  # noqa: E402
from app.native_menu_models import (  # noqa: E402
    GuardChallenge, GuardEvent, GuardSession, MenuCoreBuild,
)
from app.security import create_admin_token  # noqa: E402
from app.services import guard_service  # noqa: E402

DEV = "dev_" + "9" * 32
HOST_CERT = "55" * 32
INSTALL = "inst_" + "a" * 24


class GuardServiceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}
        cls.priv = Ed25519PrivateKey.generate()
        cls.pub_hex = cls.priv.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw).hex()
        cls.settings = get_settings()
        cls._old_pub = cls.settings.guard_core_public_key
        cls._old_token = cls.settings.guard_build_token
        cls._old_mode = cls.settings.guard_default_mode
        cls.settings.guard_core_public_key = cls.pub_hex
        cls.settings.guard_build_token = "build-test-token"
        cls.settings.guard_default_mode = "log"
        cls.core_build_id = "gcb_test_guard_001"
        cls.verify_key = "11" * 32
        cls._register_build()

    @classmethod
    def _register_build(cls):
        manifest = {
            "schema": 1,
            "core_build_id": cls.core_build_id,
            "core_version": "1.0.0",
            "template_hash": "22" * 32,
            "guard_hash": "33" * 32,
            "games": ["starry_self"],
            "watermark": "wm_test",
            "build_time": int(time.time()),
            "host_certs": [HOST_CERT],
        }
        sig = cls.priv.sign(guard_service.canonical_manifest(manifest)).hex()
        payload = {
            "core_build_id": cls.core_build_id,
            "core_version": "1.0.0",
            "manifest": manifest,
            "signature": sig,
            "core_hash": "44" * 32,
            "verify_key": cls.verify_key,
            "watermark": "wm_test",
            "games": ["starry_self"],
        }
        r = cls.client.post("/v1/admin/native-menu/guard-builds/register",
                            headers={"X-Guard-Build-Token": "build-test-token"}, json=payload)
        assert r.status_code == 200, r.text

    @classmethod
    def tearDownClass(cls):
        cls.settings.guard_core_public_key = cls._old_pub
        cls.settings.guard_build_token = cls._old_token
        cls.settings.guard_default_mode = cls._old_mode
        db = SessionLocal()
        try:
            db.query(GuardSession).filter(GuardSession.device_id == DEV).delete(synchronize_session=False)
            db.query(GuardChallenge).filter(GuardChallenge.device_id == DEV).delete(synchronize_session=False)
            ids = [cls.core_build_id, "gcb_test_guard_v2"]
            db.query(MenuCoreBuild).filter(MenuCoreBuild.core_build_id.in_(ids)).delete(synchronize_session=False)
            db.query(GuardEvent).filter(GuardEvent.core_build_id.in_(ids)).delete(synchronize_session=False)
            db.query(SiteSetting).filter(SiteSetting.key.in_(["guard.mode", "guard.min_core_version"])).delete(synchronize_session=False)
            db.commit()
        finally:
            db.close()
        cls.client.__exit__(None, None, None)

    def _handshake(self):
        r = self.client.post("/v1/guard/challenge", json={
            "core_build_id": self.core_build_id, "device_id": DEV,
            "install_id": INSTALL, "client_nonce": "cn1", "host_cert_sha256": HOST_CERT,
        })
        self.assertEqual(r.status_code, 200, r.text)
        d = r.json()["data"]
        proof = guard_service.expected_proof(
            self.verify_key, self.core_build_id, DEV, INSTALL,
            d["challenge"], d["server_nonce"], HOST_CERT,
        )
        r2 = self.client.post("/v1/guard/session", json={
            "core_build_id": self.core_build_id, "device_id": DEV,
            "install_id": INSTALL, "challenge": d["challenge"],
            "server_nonce": d["server_nonce"], "proof": proof, "host_cert_sha256": HOST_CERT,
        })
        self.assertEqual(r2.status_code, 200, r2.text)
        return d, r2.json()["data"]

    def _signed_headers(self, session, method, path, body=b"", nonce="n1", ts=None):
        ts = str(ts if ts is not None else int(time.time() * 1000))
        raw = body.decode("utf-8") if isinstance(body, bytes) else body
        body_sha = hashlib.sha256((raw or "").encode("utf-8")).hexdigest()
        canonical = guard_service.canonical_request(method, path, ts, nonce, body_sha, DEV, self.core_build_id)
        sig = hmac.new(bytes.fromhex(session["session_key"]), canonical.encode(), hashlib.sha256).hexdigest()
        return {
            "X-Core-Id": self.core_build_id,
            "X-Core-Build": "1.0.0",
            "X-Device-Id": DEV,
            "X-Guard-Session": session["session_id"],
            "X-Timestamp": ts,
            "X-Nonce": nonce,
            "X-Signature": sig,
        }

    def test_guard_full_flow_enforce_encrypt_and_revoke(self):
        # 登记校验：错误 build token / 篡改签名被拒绝
        bad = self.client.post("/v1/admin/native-menu/guard-builds/register",
                               headers={"X-Guard-Build-Token": "wrong"}, json={
            "core_build_id": "x", "core_version": "1", "manifest": {},
            "signature": "00", "verify_key": "00" * 32,
        })
        self.assertIn(bad.status_code, (400, 401))
        bad_sig = self.client.post("/v1/admin/native-menu/guard-builds/register",
                                   headers={"X-Guard-Build-Token": "build-test-token"}, json={
            "core_build_id": self.core_build_id, "core_version": "1.0.0",
            "manifest": {"core_build_id": self.core_build_id, "core_version": "1.0.0"},
            "signature": "00" * 64, "verify_key": self.verify_key,
        })
        self.assertEqual(bad_sig.status_code, 400)
        # 后台列表/设置接口
        builds = self.client.get("/v1/admin/native-menu/guard-builds", headers=self.headers)
        self.assertEqual(builds.status_code, 200)
        self.assertTrue(any(b["core_build_id"] == self.core_build_id for b in builds.json()["data"]))
        self.assertEqual(self.client.get("/v1/admin/native-menu/guard-settings").status_code, 401)
        st = self.client.post("/v1/admin/native-menu/guard-settings", headers=self.headers,
                              json={"mode": "enforce", "min_core_version": "1.0.0"})
        self.assertEqual(st.status_code, 200, st.text)
        self.assertEqual(st.json()["data"]["mode"], "enforce")
        try:
            # 最低核心版本拦截：高于当前版本时 challenge 拒绝
            self.client.post("/v1/admin/native-menu/guard-settings", headers=self.headers,
                             json={"mode": "enforce", "min_core_version": "9.9.9"})
            too_low = self.client.post("/v1/guard/challenge", json={
                "core_build_id": self.core_build_id, "device_id": DEV,
                "install_id": INSTALL, "client_nonce": "cnlow", "host_cert_sha256": HOST_CERT,
            })
            self.assertEqual(too_low.status_code, 403)
            self.assertIn("core_version_too_low", too_low.text)
            self.client.post("/v1/admin/native-menu/guard-settings", headers=self.headers,
                             json={"mode": "enforce", "min_core_version": "1.0.0"})
            # 无签名请求被拒绝
            r = self.client.get("/v1/native-menu/terms")
            self.assertEqual(r.status_code, 403)
            # 宿主签名证书不在白名单 → 拒绝
            wrong_host = self.client.post("/v1/guard/challenge", json={
                "core_build_id": self.core_build_id, "device_id": DEV,
                "install_id": INSTALL, "client_nonce": "cn0", "host_cert_sha256": "66" * 32,
            })
            self.assertEqual(wrong_host.status_code, 403)
            self.assertIn("host_cert_mismatch", wrong_host.text)
            # 错误 proof 握手被拒绝
            ch = self.client.post("/v1/guard/challenge", json={
                "core_build_id": self.core_build_id, "device_id": DEV,
                "install_id": INSTALL, "client_nonce": "cn2", "host_cert_sha256": HOST_CERT,
            }).json()["data"]
            bad_sess = self.client.post("/v1/guard/session", json={
                "core_build_id": self.core_build_id, "device_id": DEV,
                "install_id": INSTALL, "challenge": ch["challenge"],
                "server_nonce": ch["server_nonce"], "proof": "00" * 32, "host_cert_sha256": HOST_CERT,
            })
            self.assertEqual(bad_sess.status_code, 403)
            # 正确握手 + 签名请求 + 响应加密
            _, sess = self._handshake()
            session = None
            db = SessionLocal()
            try:
                row = db.query(GuardSession).filter(GuardSession.session_id == sess["session_id"]).one()
                session = {"session_id": row.session_id, "session_key": row.session_key}
            finally:
                db.close()
            path = "/v1/native-menu/terms"
            hdr = self._signed_headers(session, "GET", path, body=b"", nonce="nonce_ok_1_abcdef")
            r = self.client.get(path, headers=hdr)
            self.assertEqual(r.status_code, 200, r.text)
            env = r.json()
            self.assertEqual(env.get("guard_enc"), 1)
            plain = guard_service.decrypt_payload("resp", session["session_key"], env)
            data = json.loads(plain.decode("utf-8"))
            self.assertTrue(data["ok"])
            self.assertIn("title", data["data"])
            # 重放同一 nonce → 403 guard_replay
            r_rep = self.client.get(path, headers=self._signed_headers(session, "GET", path, body=b"", nonce="nonce_ok_1_abcdef"))
            self.assertEqual(r_rep.status_code, 403)
            self.assertIn("guard_replay", r_rep.text)
            # 错误签名 → 403 guard_invalid
            bad_hdr = self._signed_headers(session, "GET", path, body=b"", nonce="nonce_bad_1_abcdef")
            bad_hdr["X-Signature"] = "00" * 32
            r_bad = self.client.get(path, headers=bad_hdr)
            self.assertEqual(r_bad.status_code, 403)
            self.assertIn("guard_invalid", r_bad.text)
            # 过期时间戳 → 403
            old_hdr = self._signed_headers(session, "GET", path, body=b"", nonce="nonce_old_1_abcdef",
                                          ts=int(time.time() * 1000) - 10 * 60 * 1000)
            r_old = self.client.get(path, headers=old_hdr)
            self.assertEqual(r_old.status_code, 403)
            # 撤销核心 → challenge/现有 session 均拒绝
            rv = self.client.post("/v1/admin/native-menu/guard-builds/%s/status" % self.core_build_id,
                                  headers=self.headers, json={"status": "revoked"})
            self.assertEqual(rv.status_code, 200, rv.text)
            r_rev = self.client.get(path, headers=self._signed_headers(session, "GET", path, body=b"", nonce="nonce_rev_1_abcdef"))
            self.assertEqual(r_rev.status_code, 403)
            self.assertIn("core_revoked", r_rev.text)
            ch_rev = self.client.post("/v1/guard/challenge", json={
                "core_build_id": self.core_build_id, "device_id": DEV,
                "install_id": INSTALL, "client_nonce": "cn3", "host_cert_sha256": HOST_CERT,
            })
            self.assertEqual(ch_rev.status_code, 403)
            # 后台事件日志存在拦截记录
            ev = self.client.get("/v1/admin/native-menu/guard-events", headers=self.headers,
                                 params={"core_build_id": self.core_build_id})
            self.assertEqual(ev.status_code, 200)
            self.assertGreaterEqual(ev.json()["meta"]["total"], 3)
            # 恢复 active 供后续测试/清理
            self.assertEqual(self.client.post("/v1/admin/native-menu/guard-builds/%s/status" % self.core_build_id,
                                              headers=self.headers, json={"status": "active"}).status_code, 200)
        finally:
            # 还原 log 模式，避免污染其它测试
            self.client.post("/v1/admin/native-menu/guard-settings", headers=self.headers,
                             json={"mode": "log", "min_core_version": ""})

    def _v2_payload(self, core_id="gcb_test_guard_v2", mutate=None):
        manifest = {
            "schema": 2,
            "core_build_id": core_id,
            "core_version": "1.0.0",
            "template_hash": "22" * 32,
            "guard_hash": "33" * 32,
            "hook_hash": "55" * 32,
            "games": ["starry_self"],
            "watermark": "wm_v2",
            "build_time": int(time.time()),
            "params_variant": 12345,
            "host_certs": [HOST_CERT],
            "artifacts": {
                "menu.apk": {"name": "menu.apk", "size": 100, "sha256": "22" * 32},
                "hook": {"name": "libhook.so", "size": 10, "sha256": "55" * 32},
                "guard.so": {"name": "libstarryguard.so", "size": 20, "sha256": "33" * 32},
            },
        }
        if mutate:
            mutate(manifest)
        sig = self.priv.sign(guard_service.canonical_manifest(manifest)).hex()
        return {
            "core_build_id": core_id, "core_version": "1.0.0", "manifest": manifest,
            "signature": sig, "core_hash": "44" * 32, "verify_key": self.verify_key,
            "watermark": "wm_v2", "games": ["starry_self"],
        }

    def test_schema2_manifest_validation(self):
        ok = self.client.post("/v1/admin/native-menu/guard-builds/register",
                              headers={"X-Guard-Build-Token": "build-test-token"},
                              json=self._v2_payload())
        self.assertEqual(ok.status_code, 200, ok.text)
        bad_hash = self._v2_payload(mutate=lambda m: m["artifacts"]["guard.so"].__setitem__("sha256", "66" * 32))
        r1 = self.client.post("/v1/admin/native-menu/guard-builds/register",
                              headers={"X-Guard-Build-Token": "build-test-token"}, json=bad_hash)
        self.assertEqual(r1.status_code, 400)
        bad_size = self._v2_payload(mutate=lambda m: m["artifacts"]["hook"].__setitem__("size", 0))
        r2 = self.client.post("/v1/admin/native-menu/guard-builds/register",
                              headers={"X-Guard-Build-Token": "build-test-token"}, json=bad_size)
        self.assertEqual(r2.status_code, 400)
        bad_hook = self._v2_payload(mutate=lambda m: m.__setitem__("hook_hash", "zz" * 32))
        r3 = self.client.post("/v1/admin/native-menu/guard-builds/register",
                              headers={"X-Guard-Build-Token": "build-test-token"}, json=bad_hook)
        self.assertEqual(r3.status_code, 400)

    def test_log_mode_allows_legacy_without_headers(self):
        self.assertEqual(self.client.post("/v1/admin/native-menu/guard-settings", headers=self.headers,
                                          json={"mode": "log"}).status_code, 200)
        r = self.client.get("/v1/native-menu/terms")
        self.assertEqual(r.status_code, 200)
        self.assertIn("data", r.json())
