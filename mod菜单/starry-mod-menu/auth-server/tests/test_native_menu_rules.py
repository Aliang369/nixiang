"""原生菜单解锁方式（会员/定制/积分）与账号维度访问控制 —— 离线回归（2026-12-18）。"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
import uuid
from datetime import timedelta
from unittest import mock

_TMP = tempfile.mkdtemp(prefix="native-rules-test-")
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
    NativeMenuCustomAccount,
    NativeMenuPointLog,
    NativeMenuPointUnlock,
)
from app.security import create_admin_token, utcnow  # noqa: E402
from app.services import native_menu_service as svc, wp_points  # noqa: E402

DEV = "dev_" + "7" * 32
DEV2 = "dev_" + "6" * 32

VIP_LEVELS = [
    {"level": 1, "name": "超级会员", "enabled": True},
    {"level": 2, "name": "钻石会员", "enabled": False},
]


def _toggle(item_id):
    return {"id": item_id, "type": "TOGGLE", "actionId": "act." + item_id,
            "label": item_id, "description": item_id + " desc", "defaultValue": False}


def _manifest(gid, label="v1", items=None):
    if items is None:
        items = [_toggle("f.a"), _toggle("f.b"), _toggle("f.c")]
    return {
        "schemaVersion": 1, "gameId": gid, "gameName": "解锁测试", "title": "解锁测试",
        "subtitle": "", "versionLabel": label,
        "tabs": [{"id": "gameplay", "label": "游戏功能", "iconKey": "bolt", "accentKey": "violet",
                   "kicker": "", "desc": "", "subtitle": "",
                   "sections": [{"id": "main", "title": "主区", "items": items}]}],
    }


def _email_user(email):
    table = {
        "alice@example.com": {"id": 5001, "user_email": "alice@example.com", "user_login": "alice"},
        "bob@example.com": {"id": 5002, "user_email": "bob@example.com", "user_login": "bob"},
    }
    return table.get((email or "").strip().lower())


class NativeMenuRulesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}

    @classmethod
    def tearDownClass(cls):
        cls.client.__exit__(None, None, None)

    def _report(self, gid, label="v1", items=None):
        r = self.client.post("/v1/native-menu/report", json={
            "device_id": DEV, "manifest": _manifest(gid, label, items)})
        self.assertEqual(r.status_code, 200, r.text)
        data = r.json()["data"]
        return data["fingerprint"], data["version_id"]

    def _approve(self, vid, keys):
        r = self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid,
                             headers=self.headers, json={"allowed": keys})
        self.assertEqual(r.status_code, 200, r.text)
        return r.json()["data"]

    def _rules(self, vid, payload):
        return self.client.post("/v1/admin/native-menu/versions/%d/rules" % vid,
                                headers=self.headers, json=payload)

    def _detail(self, vid):
        return self.client.get("/v1/admin/native-menu/versions/%d" % vid,
                               headers=self.headers).json()["data"]

    def _block(self, detail, key):
        return next(b for b in detail["blocks"] if b["key"] == key)

    def _session(self, gid, wp_user_id=5001, device=DEV):
        token = "tok_" + uuid.uuid4().hex
        db = SessionLocal()
        try:
            db.add(SessionToken(token=token, wp_user_id=wp_user_id, wp_username="alice_u",
                                game_id=gid, device_id=device,
                                expires_at=utcnow() + timedelta(hours=2), revoked=False))
            db.commit()
        finally:
            db.close()
        return token

    def test_admin_rules_single_bulk_validation_and_inheritance(self):
        gid = "nm_rules_%d" % id(self)
        fp1, vid1 = self._report(gid, "v1")
        self._approve(vid1, ["f.a", "f.b", "f.c"])

        with mock.patch.object(svc.wp_auth, "list_vip_levels", return_value=VIP_LEVELS), \
                mock.patch.object(svc.wp_auth, "find_user_by_email", side_effect=_email_user):
            # 单功能：会员专属
            r = self._rules(vid1, {"keys": ["f.a"], "unlock_type": "vip", "vip_level": 1})
            self.assertEqual(r.status_code, 200, r.text)
            d = r.json()["data"]
            b = self._block(d, "f.a")
            self.assertEqual((b["unlock_type"], b["vip_level"]), ("vip", 1))
            self.assertEqual(self._block(d, "f.b")["unlock_type"], "free")
            # 未启用/非法等级拒绝
            self.assertEqual(self._rules(vid1, {"keys": ["f.a"], "unlock_type": "vip", "vip_level": 2}).status_code, 400)
            self.assertEqual(self._rules(vid1, {"keys": ["f.a"], "unlock_type": "vip", "vip_level": 0}).status_code, 400)
            # 客户端看到 vip 规则（含等级名）
            e = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": fp1}).json()["data"]
            self.assertEqual(e["feature_rules"]["f.a"], {"type": "vip", "vip_level": 1, "vip_name": "超级会员"})
            self.assertNotIn("f.b", e["feature_rules"])
            # 单功能：积分解锁（24 小时）
            r = self._rules(vid1, {"keys": ["f.b"], "unlock_type": "points", "points_cost": 100, "points_mode": "day"})
            self.assertEqual(r.status_code, 200, r.text)
            b = self._block(r.json()["data"], "f.b")
            self.assertEqual((b["unlock_type"], b["points_cost"], b["points_mode"]), ("points", 100, "day"))
            self.assertEqual(self._rules(vid1, {"keys": ["f.b"], "unlock_type": "points", "points_cost": 0, "points_mode": "day"}).status_code, 400)
            self.assertEqual(self._rules(vid1, {"keys": ["f.b"], "unlock_type": "points", "points_cost": 10, "points_mode": "week"}).status_code, 400)
            # 单功能：定制专属（按邮箱绑定、去重、规范化）
            r = self._rules(vid1, {"keys": ["f.c"], "unlock_type": "custom",
                                   "custom_emails": ["Alice@Example.com", "bob@example.com", "alice@example.com", ""]})
            self.assertEqual(r.status_code, 200, r.text)
            b = self._block(r.json()["data"], "f.c")
            self.assertEqual(b["unlock_type"], "custom")
            self.assertEqual([a["wp_user_id"] for a in b["custom_accounts"]], [5001, 5002])
            self.assertEqual([a["email"] for a in b["custom_accounts"]], ["alice@example.com", "bob@example.com"])
            # 未注册邮箱拒绝且不改已绑定
            bad = self._rules(vid1, {"keys": ["f.c"], "unlock_type": "custom",
                                     "custom_emails": ["nobody@example.com"]})
            self.assertEqual(bad.status_code, 400)
            self.assertIn("未找到社区账号", bad.json()["message"])
            self.assertEqual(len(self._block(self._detail(vid1), "f.c")["custom_accounts"]), 2)
            # 整版本批量：全部功能绑同一批定制账号
            r = self._rules(vid1, {"keys": ["f.a", "f.b", "f.c"], "unlock_type": "custom",
                                   "custom_emails": ["alice@example.com"]})
            self.assertEqual(r.status_code, 200, r.text)
            d = r.json()["data"]
            for key in ("f.a", "f.b", "f.c"):
                b = self._block(d, key)
                self.assertEqual(b["unlock_type"], "custom")
                self.assertEqual([a["wp_user_id"] for a in b["custom_accounts"]], [5001])
            # 整版本批量：全部积分解锁（永久）
            r = self._rules(vid1, {"keys": ["f.a", "f.b", "f.c"], "unlock_type": "points",
                                   "points_cost": 200, "points_mode": "permanent"})
            self.assertEqual(r.status_code, 200, r.text)
            d = r.json()["data"]
            for key in ("f.a", "f.b", "f.c"):
                b = self._block(d, key)
                self.assertEqual((b["unlock_type"], b["points_cost"], b["points_mode"]), ("points", 200, "permanent"))
                self.assertEqual(b["custom_accounts"], [], "非 custom 应清掉定制绑定")
            # 恢复成定制 + 积分混合，用于验证新版本继承
            self._rules(vid1, {"keys": ["f.a"], "unlock_type": "custom", "custom_emails": ["alice@example.com"]})
            self._rules(vid1, {"keys": ["f.b"], "unlock_type": "points", "points_cost": 100, "points_mode": "day"})
            self._rules(vid1, {"keys": ["f.c"], "unlock_type": "vip", "vip_level": 1})
            # 未知功能 / 空 keys / 未知类型
            self.assertEqual(self._rules(vid1, {"keys": ["f.nope"], "unlock_type": "free"}).status_code, 400)
            self.assertEqual(self._rules(vid1, {"keys": [], "unlock_type": "free"}).status_code, 422)
            self.assertEqual(self._rules(vid1, {"keys": ["f.a"], "unlock_type": "card"}).status_code, 400)

            # 新版本上报：同 key 定义未变 → 继承解锁方式与定制账号
            fp2, vid2 = self._report(gid, "v2")
            d2 = self._detail(vid2)
            self.assertEqual(self._block(d2, "f.a")["unlock_type"], "custom")
            self.assertEqual([a["wp_user_id"] for a in self._block(d2, "f.a")["custom_accounts"]], [5001])
            b2 = self._block(d2, "f.b")
            self.assertEqual((b2["unlock_type"], b2["points_cost"], b2["points_mode"]), ("points", 100, "day"))
            self.assertEqual(self._block(d2, "f.c")["unlock_type"], "vip")
            self.assertEqual(self._block(d2, "f.c")["vip_level"], 1)
            # 版本详情不再下发布设备列表，只保留 usage 计数
            self.assertNotIn("devices", d2)
            self.assertIn("device_count", d2)

            # VIP 等级接口（管理端）
            lr = self.client.get("/v1/admin/native-menu/vip-levels", headers=self.headers)
            self.assertEqual(lr.status_code, 200, lr.text)
            self.assertEqual([x["name"] for x in lr.json()["data"]["levels"]], ["超级会员", "钻石会员"])
            self.assertEqual(self.client.get("/v1/admin/native-menu/vip-levels").status_code, 401)

    def test_account_access_and_points_unlock_day_and_permanent(self):
        gid = "nm_access_%d" % id(self)
        fp, vid = self._report(gid, "v1")
        self._approve(vid, ["f.a", "f.b", "f.c"])
        with mock.patch.object(svc.wp_auth, "list_vip_levels", return_value=VIP_LEVELS), \
                mock.patch.object(svc.wp_auth, "find_user_by_email", side_effect=_email_user):
            self.assertEqual(self._rules(vid, {"keys": ["f.a"], "unlock_type": "vip", "vip_level": 1}).status_code, 200)
            self.assertEqual(self._rules(vid, {"keys": ["f.b"], "unlock_type": "custom",
                                                 "custom_emails": ["alice@example.com"]}).status_code, 200)
            self.assertEqual(self._rules(vid, {"keys": ["f.c"], "unlock_type": "points",
                                                 "points_cost": 100, "points_mode": "day"}).status_code, 200)
        token = self._session(gid)
        body = {"game_id": gid, "fingerprint": fp, "device_id": DEV, "token": token}
        user = {"id": 5001, "user_email": "alice@example.com", "user_login": "alice"}

        profile = {"avatar_url": "", "points": 150}
        vip = {"vip_level": 0, "vip_name": None, "vip_exp_date": None}
        with mock.patch.object(svc.wp_auth, "find_wp_user_by_id", return_value=user), \
                mock.patch.object(svc.wp_auth, "get_account_profile", side_effect=lambda *a, **k: dict(profile)), \
                mock.patch.object(svc.wp_auth, "get_vip_info", side_effect=lambda *a, **k: dict(vip)):
            # 无 token / 错设备 → 401
            bad = dict(body, token="nope")
            self.assertEqual(self.client.post("/v1/native-menu/account-access", json=bad).status_code, 401)
            bad_dev = dict(body, device_id=DEV2)
            self.assertEqual(self.client.post("/v1/native-menu/account-access", json=bad_dev).status_code, 401)
            # 普通用户：VIP 未命中、定制命中、积分未解锁
            r = self.client.post("/v1/native-menu/account-access", json=body)
            self.assertEqual(r.status_code, 200, r.text)
            d = r.json()["data"]
            self.assertEqual(d["points"], 150)
            self.assertEqual(d["vip_level"], 0)
            self.assertEqual(d["features"]["f.a"]["ok"], False)
            self.assertEqual(d["features"]["f.b"]["ok"], True)
            self.assertEqual(d["features"]["f.c"]["ok"], False)
            # 超级会员：VIP 项命中
            vip.update({"vip_level": 1, "vip_name": "超级会员"})
            d = self.client.post("/v1/native-menu/account-access", json=body).json()["data"]
            self.assertEqual(d["features"]["f.a"]["ok"], True)
            self.assertEqual((d["vip_level"], d["vip_name"]), (1, "超级会员"))
            # 超级会员：积分解锁功能也免费使用，无需扣分/生成日志或解锁记录
            self.assertEqual(d["features"]["f.c"]["ok"], True)
            self.assertIsNone(d["features"]["f.c"]["expires_at"])
            with mock.patch.object(svc.wp_points, "deduct_points") as vip_deduct:
                r = self.client.post("/v1/native-menu/points-unlock", json=dict(body, feature_key="f.c"))
                self.assertEqual(r.status_code, 200, r.text)
                self.assertEqual(r.json()["data"]["cost"], 0)
                self.assertEqual(r.json()["data"]["already_unlocked"], True)
                self.assertFalse(vip_deduct.called)
            db = SessionLocal()
            try:
                self.assertEqual(db.query(NativeMenuPointUnlock).filter(NativeMenuPointUnlock.wp_user_id == 5001).count(), 0)
            finally:
                db.close()
            # 恢复普通用户，后续验证积分解锁真实扣分流程
            vip.update({"vip_level": 0, "vip_name": None, "vip_exp_date": None})
            self.assertEqual(self.client.post("/v1/native-menu/account-access", json=body)
                             .json()["data"]["features"]["f.c"]["ok"], False)

            # 积分解锁（24 小时）：扣 100 分，落本地日志 + 解锁记录
            profile["points"] = 50  # 扣款后社区实时积分
            with mock.patch.object(svc.wp_points, "deduct_points", return_value={"before": 150, "after": 50}) as deduct:
                r = self.client.post("/v1/native-menu/points-unlock", json=dict(body, feature_key="f.c"))
                self.assertEqual(r.status_code, 200, r.text)
                res = r.json()["data"]
                self.assertEqual(res["cost"], 100)
                self.assertEqual(res["unlock_mode"], "day")
                self.assertFalse(res["already_unlocked"])
                self.assertEqual(res["access"]["points"], 50)
                self.assertEqual(res["access"]["features"]["f.c"]["ok"], True)
                deduct.assert_called_once_with(5001, 100)
                # 有效期内再次点击：不重复扣分
                r2 = self.client.post("/v1/native-menu/points-unlock", json=dict(body, feature_key="f.c"))
                self.assertEqual(r2.status_code, 200, r2.text)
                self.assertTrue(r2.json()["data"]["already_unlocked"])
                self.assertEqual(r2.json()["data"]["cost"], 0)
                self.assertEqual(deduct.call_count, 1)
            db = SessionLocal()
            try:
                log_row = db.query(NativeMenuPointLog).filter(NativeMenuPointLog.wp_user_id == 5001).one()
                self.assertEqual((log_row.cost, log_row.points_before, log_row.points_after, log_row.unlock_mode),
                                 (100, 150, 50, "day"))
                self.assertEqual(log_row.account_email, "alice@example.com")
                unlock_row = db.query(NativeMenuPointUnlock).filter(NativeMenuPointUnlock.wp_user_id == 5001).one()
                self.assertEqual(unlock_row.unlock_mode, "day")
                self.assertIsNotNone(unlock_row.expires_at)
                # 手工让 24 小时锁过期 → 未解锁
                unlock_row.expires_at = utcnow() - timedelta(minutes=1)
                db.commit()
            finally:
                db.close()
            d = self.client.post("/v1/native-menu/account-access", json=body).json()["data"]
            self.assertEqual(d["features"]["f.c"]["ok"], False)

            # 不足积分：400，不产生新记录/不改解锁
            with mock.patch.object(svc.wp_points, "deduct_points",
                                   side_effect=wp_points.InsufficientPoints(20)) as deduct2:
                r = self.client.post("/v1/native-menu/points-unlock", json=dict(body, feature_key="f.c"))
                self.assertEqual(r.status_code, 400)
                self.assertIn("积分不足", r.json()["message"])
                self.assertEqual(deduct2.call_count, 1)
            db = SessionLocal()
            try:
                self.assertEqual(db.query(NativeMenuPointLog).filter(NativeMenuPointLog.wp_user_id == 5001).count(), 1)
            finally:
                db.close()

            # 非积分功能 / 未放行 → 400
            r = self.client.post("/v1/native-menu/points-unlock", json=dict(body, feature_key="f.a"))
            self.assertEqual(r.status_code, 400)
            self.assertIn("不是积分解锁", r.json()["message"])

            # 改为永久解锁并购买（先清理过期记录不影响；直接以永久模式扣 120）
            with mock.patch.object(svc.wp_auth, "list_vip_levels", return_value=VIP_LEVELS):
                self.assertEqual(self._rules(vid, {"keys": ["f.c"], "unlock_type": "points",
                                                     "points_cost": 120, "points_mode": "permanent"}).status_code, 200)
            profile["points"] = 30
            with mock.patch.object(svc.wp_points, "deduct_points", return_value={"before": 150, "after": 30}) as deduct3:
                r = self.client.post("/v1/native-menu/points-unlock", json=dict(body, feature_key="f.c"))
                self.assertEqual(r.status_code, 200, r.text)
                res = r.json()["data"]
                self.assertEqual((res["unlock_mode"], res["cost"]), ("permanent", 120))
                self.assertIsNone(res["expires_at"])
                self.assertEqual(res["access"]["features"]["f.c"]["ok"], True)
                deduct3.assert_called_once_with(5001, 120)
            db = SessionLocal()
            try:
                unlock_row = db.query(NativeMenuPointUnlock).filter(NativeMenuPointUnlock.wp_user_id == 5001).one()
                self.assertEqual(unlock_row.unlock_mode, "permanent")
                self.assertIsNone(unlock_row.expires_at)
                self.assertEqual(db.query(NativeMenuPointLog).filter(NativeMenuPointLog.wp_user_id == 5001).count(), 2)
            finally:
                db.close()
            d = self.client.post("/v1/native-menu/account-access", json=body).json()["data"]
            self.assertEqual(d["features"]["f.c"]["ok"], True)
            self.assertIsNone(d["features"]["f.c"]["expires_at"])

            # 后台「积分消耗」日志：两条扣减、账号过滤、鉴权
            self.assertEqual(self.client.get("/v1/admin/native-menu/point-logs").status_code, 401)
            pl = self.client.get("/v1/admin/native-menu/point-logs",
                                 params={"q": "alice@example.com"}, headers=self.headers)
            self.assertEqual(pl.status_code, 200, pl.text)
            rows = pl.json()["data"]
            self.assertEqual(pl.json()["meta"]["total"], 2)
            self.assertEqual([r["unlock_mode"] for r in rows], ["permanent", "day"])
            self.assertEqual([(r["cost"], r["points_before"], r["points_after"]) for r in rows],
                             [(120, 150, 30), (100, 150, 50)])
            self.assertEqual(rows[0]["game_id"], gid)
            self.assertEqual(rows[0]["account_email"], "alice@example.com")
            self.assertIn("points_before", rows[0])
            none = self.client.get("/v1/admin/native-menu/point-logs",
                                   params={"q": "alice@example.com", "game_id": "no_such"},
                                   headers=self.headers).json()
            self.assertEqual((none["data"], none["meta"]["total"]), ([], 0))


if __name__ == "__main__":
    unittest.main()