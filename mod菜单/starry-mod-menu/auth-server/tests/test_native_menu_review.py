"""原生菜单上报 / 审核 / 按版本放行 —— 离线回归（2026-12-17）。

只跑临时 SQLite，不连生产。覆盖：清单规范化与内容指纹去重、上报设备记录、
审核状态机（pending/approved/rejected/retired）、按 key 放行、同 key 定义未变继承、
新功能默认关闭、旧 games/feature_flags 表不受影响。
"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest
from datetime import timedelta

_TMP = tempfile.mkdtemp(prefix="native-menu-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.models import FeatureFlag, Game, MenuTemplate  # noqa: E402
from app.native_menu_models import NativeMenuGame, NativeMenuVersion  # noqa: E402
from app.security import create_admin_token, utcnow  # noqa: E402
from app.services import native_menu_service as svc  # noqa: E402


def _toggle(item_id, label=None, default=True):
    return {
        "id": item_id, "type": "TOGGLE", "actionId": "act." + item_id,
        "label": label or item_id, "description": item_id + " desc",
        "defaultValue": default,
    }


def _slider(item_id):
    return {
        "id": item_id, "type": "SLIDER", "actionId": "act." + item_id,
        "label": "数值" + item_id, "description": "slider desc",
        "min": 1, "max": 100, "step": 1, "unit": "x", "decimals": 0,
        "defaultValue": 25,
    }


def _manifest(game_id, version_label="v1", items=None):
    if items is None:
        items = [_toggle("f.toggle"), _slider("f.slider")]
    return {
        "schemaVersion": 1,
        "gameId": game_id,
        "gameName": "原生菜单测试",
        "title": "原生菜单测试",
        "subtitle": "sub",
        "versionLabel": version_label,
        "tabs": [
            {
                "id": "gameplay", "label": "游戏功能", "iconKey": "bolt",
                "accentKey": "violet", "kicker": "K", "desc": "d", "subtitle": "s",
                "sections": [{"id": "main", "title": "主功能区", "items": items}],
            },
            {
                "id": "account", "label": "我的账号", "iconKey": "user",
                "accentKey": "gold", "kicker": "", "desc": "", "subtitle": "",
                "sections": [],
            },
        ],
    }


class NativeMenuReviewTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}

    @classmethod
    def tearDownClass(cls):
        cls.client.__exit__(None, None, None)

    def test_report_dedupe_review_and_entitlement(self):
        gid = "nm_flow_%d" % id(self)
        manifest = _manifest(gid)
        body = {"game_id": gid, "device_id": "dev_" + "1" * 32,
                "app_version_name": "1.0.0", "app_version_code": 1, "manifest": manifest}
        r = self.client.post("/v1/native-menu/report", json=body)
        self.assertEqual(r.status_code, 200, r.text)
        data = r.json()["data"]
        fp = data["fingerprint"]
        self.assertEqual(len(fp), 64)
        self.assertEqual(data["status"], "pending")
        self.assertEqual(data["allowed"], [])
        self.assertEqual(data["feature_count"], 2)
        vid = data["version_id"]

        # 第二台设备上报同一内容 -> 同指纹同版本，不新增待审
        body2 = dict(body, device_id="dev_" + "2" * 32)
        r2 = self.client.post("/v1/native-menu/report", json=body2)
        self.assertEqual(r2.status_code, 200)
        self.assertEqual(r2.json()["data"]["fingerprint"], fp)
        self.assertEqual(r2.json()["data"]["version_id"], vid)

        # 未审核不改变放行
        e = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": fp})
        self.assertEqual(e.json()["data"]["status"], "pending")
        self.assertEqual(e.json()["data"]["allowed"], [])

        # 管理端需要登录
        self.assertEqual(self.client.get("/v1/admin/native-menu/games").status_code, 401)

        # 已发布列表看不到（还没过审）；state=all 才看得到
        listed = self.client.get("/v1/admin/native-menu/games", headers=self.headers).json()["data"]
        self.assertFalse(any(x["game_id"] == gid for x in listed))
        all_rows = self.client.get("/v1/admin/native-menu/games",
                                   params={"state": "all"}, headers=self.headers).json()["data"]
        row = next(x for x in all_rows if x["game_id"] == gid)
        self.assertEqual(row["pending_count"], 1)
        self.assertEqual(row["approved_count"], 0)
        self.assertTrue(row["has_pending"])

        pending = self.client.get("/v1/admin/native-menu/pending", headers=self.headers).json()["data"]
        self.assertIn(vid, [p["id"] for p in pending])

        detail = self.client.get("/v1/admin/native-menu/versions/%d" % vid,
                                 headers=self.headers).json()["data"]
        self.assertEqual(detail["report_count"], 2)
        self.assertEqual(detail["device_count"], 2)
        self.assertEqual(len(detail["features"]), 2)
        self.assertTrue(all(not f["allowed"] for f in detail["features"]))
        self.assertEqual(detail["diff"]["added"], ["f.toggle", "f.slider"])

        # 通过并只放行一项
        ap = self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid,
                              headers=self.headers,
                              json={"note": "ok", "allowed": ["f.toggle"]})
        self.assertEqual(ap.status_code, 200, ap.text)
        self.assertEqual(ap.json()["data"]["status"], "approved")
        e = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": fp})
        self.assertEqual(e.json()["data"]["status"], "approved")
        self.assertEqual(e.json()["data"]["allowed"], ["f.toggle"])

        # 审核通过后进「原生菜单游戏列表」（旧游戏列表仍是独立的，不含它）
        listed = self.client.get("/v1/admin/native-menu/games", headers=self.headers).json()["data"]
        self.assertTrue(any(x["game_id"] == gid for x in listed))

        # 改放行开关 -> 立刻反映到授权接口
        pp = self.client.post("/v1/admin/native-menu/versions/%d/policies" % vid,
                              headers=self.headers, json={"allowed": ["f.slider"]})
        self.assertEqual(pp.status_code, 200, pp.text)
        e = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": fp})
        self.assertEqual(e.json()["data"]["allowed"], ["f.slider"])

        # 停用/恢复
        rt = self.client.post("/v1/admin/native-menu/versions/%d/retire" % vid,
                              headers=self.headers, json={"note": "stop"})
        self.assertEqual(rt.status_code, 200, rt.text)
        e = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": fp})
        self.assertEqual(e.json()["data"]["status"], "retired")
        self.assertEqual(e.json()["data"]["allowed"], [])
        rs = self.client.post("/v1/admin/native-menu/versions/%d/restore" % vid, headers=self.headers)
        self.assertEqual(rs.status_code, 200)
        e = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": fp})
        self.assertEqual(e.json()["data"]["allowed"], ["f.slider"])

        # 旧表零写入：不在旧 games / feature_flags / menu_templates
        db = SessionLocal()
        try:
            self.assertIsNone(db.query(Game).filter(Game.game_id == gid).first())
            self.assertEqual(db.query(FeatureFlag).filter(FeatureFlag.game_id == gid).count(), 0)
            self.assertIsNotNone(db.query(NativeMenuGame).filter(NativeMenuGame.game_id == gid).first())
            self.assertIsNotNone(db.query(NativeMenuVersion).filter(NativeMenuVersion.id == vid).first())
        finally:
            db.close()

    def test_new_feature_default_off_and_unchanged_definition_inherits(self):
        gid = "nm_inherit_%d" % id(self)
        v1 = _manifest(gid, "v1", [_toggle("a"), _slider("b")])
        r = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "a" * 32, "manifest": v1})
        vid1 = r.json()["data"]["version_id"]
        self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid1, headers=self.headers,
                         json={"allowed": ["a"]})

        # v2：a 只改显示名（定义未变）应继承已放行；新增 c 默认关闭；b 仍未放行
        v2 = _manifest(gid, "v2", [_toggle("a", "A 新名字"), _slider("b"), _toggle("c")])
        r = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "a" * 32, "manifest": v2})
        self.assertEqual(r.status_code, 200, r.text)
        vid2 = r.json()["data"]["version_id"]
        self.assertNotEqual(vid2, vid1)
        d2 = self.client.get("/v1/admin/native-menu/versions/%d" % vid2, headers=self.headers).json()["data"]
        allowed = {f["key"]: f["allowed"] for f in d2["features"]}
        self.assertTrue(allowed["a"], "同 key 定义未变应继承原开关")
        self.assertFalse(allowed["b"])
        self.assertFalse(allowed["c"], "新功能默认关闭")
        self.assertIn("a", d2["diff"]["renamed"])
        self.assertIn("c", d2["diff"]["added"])
        self.assertNotIn("b", d2["diff"]["removed"])

        # v3：a 的默认值变了 -> 定义变更 -> 不继承，默认关闭
        v3 = _manifest(gid, "v3", [_toggle("a", default=False), _slider("b")])
        r3 = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "a" * 32, "manifest": v3})
        vid3 = r3.json()["data"]["version_id"]
        d3 = self.client.get("/v1/admin/native-menu/versions/%d" % vid3, headers=self.headers).json()["data"]
        allowed3 = {f["key"]: f["allowed"] for f in d3["features"]}
        self.assertFalse(allowed3["a"], "定义变化的同 key 按新功能重新确认")
        self.assertIn("a", d3["diff"]["changed"])

        # 并行版本：v1 与 v2 的批准都保持有效，各自授权互不影响
        self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid2, headers=self.headers,
                         json={"allowed": ["a", "c"]})
        f1 = svc.manifest_fingerprint(svc.normalize_manifest(v1))
        e1 = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": f1})
        self.assertEqual(e1.json()["data"]["status"], "approved")
        self.assertEqual(e1.json()["data"]["allowed"], ["a"])
        f2 = r.json()["data"]["fingerprint"]
        e2 = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": f2})
        self.assertEqual(e2.json()["data"]["status"], "approved")
        self.assertEqual(e2.json()["data"]["allowed"], ["a", "c"])

    def test_validation_and_reject(self):
        gid = "nm_invalid_%d" % id(self)
        m = _manifest(gid)
        m["tabs"][0]["sections"][0]["items"].append(dict(m["tabs"][0]["sections"][0]["items"][0]))
        r = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "b" * 32, "manifest": m})
        self.assertEqual(r.status_code, 400, r.text)

        r = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "b" * 32,
                                                      "manifest": {"gameId": gid, "tabs": []}})
        self.assertEqual(r.status_code, 400)
        r = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "b" * 32,
                                                      "game_id": "other", "manifest": _manifest(gid)})
        self.assertEqual(r.status_code, 400)

        ok = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "b" * 32,
                                                           "manifest": _manifest(gid)})
        vid = ok.json()["data"]["version_id"]
        rj = self.client.post("/v1/admin/native-menu/versions/%d/reject" % vid, headers=self.headers,
                              json={"note": "不要"})
        self.assertEqual(rj.status_code, 200, rj.text)
        self.assertEqual(rj.json()["data"]["status"], "rejected")
        e = self.client.get("/v1/native-menu/entitlement",
                            params={"game_id": gid, "fingerprint": ok.json()["data"]["fingerprint"]})
        self.assertEqual(e.json()["data"]["allowed"], [])
        # 拒绝后不能直接停用
        rr = self.client.post("/v1/admin/native-menu/versions/%d/retire" % vid, headers=self.headers, json={})
        self.assertEqual(rr.status_code, 400)

    def test_game_status_stops_all_versions_and_restores(self):
        """游戏状态是整款游戏的总开关：停止后所有已发布版本都不可用，开启后恢复各自放行。"""
        gid = "nm_status_%d" % id(self)
        dev = "dev_" + "e" * 32
        r1 = self.client.post("/v1/native-menu/report", json={"device_id": dev, "manifest": _manifest(gid, "v1")})
        fp1, vid1 = r1.json()["data"]["fingerprint"], r1.json()["data"]["version_id"]
        self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid1, headers=self.headers,
                         json={"allowed": ["f.toggle"]})
        r2 = self.client.post("/v1/native-menu/report", json={"device_id": dev, "manifest": _manifest(gid, "v2")})
        fp2, vid2 = r2.json()["data"]["fingerprint"], r2.json()["data"]["version_id"]
        self.assertNotEqual(vid1, vid2)
        self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid2, headers=self.headers,
                         json={"allowed": ["f.slider"]})

        def _ent(fp):
            return self.client.get("/v1/native-menu/entitlement",
                                   params={"game_id": gid, "fingerprint": fp}).json()["data"]

        row = next(x for x in self.client.get("/v1/admin/native-menu/games", headers=self.headers,
                                              params={"state": "all"}).json()["data"] if x["game_id"] == gid)
        self.assertIs(bool(row["enabled"]), True)
        self.assertEqual(_ent(fp1)["allowed"], ["f.toggle"])
        self.assertEqual(_ent(fp2)["allowed"], ["f.slider"])

        status_url = "/v1/admin/native-menu/games/%s/status" % gid
        self.assertEqual(self.client.post(status_url, json={"enabled": False}).status_code, 401)

        resp = self.client.post(status_url, headers=self.headers, json={"enabled": False})
        self.assertEqual(resp.status_code, 200, resp.text)
        self.assertEqual(resp.json()["message"], "已停止游戏")
        self.assertIs(bool(resp.json()["data"]["enabled"]), False)

        row = next(x for x in self.client.get("/v1/admin/native-menu/games", headers=self.headers,
                                              params={"state": "all"}).json()["data"] if x["game_id"] == gid)
        self.assertIs(bool(row["enabled"]), False, "游戏列表应返回已停止状态")
        for fp in (fp1, fp2):
            e = _ent(fp)
            self.assertIs(bool(e["game_enabled"]), False)
            self.assertEqual(e["allowed"], [], "停止游戏后全部版本都不可用")
        rr = self.client.post("/v1/native-menu/report", json={"device_id": dev, "manifest": _manifest(gid, "v1")})
        self.assertEqual(rr.status_code, 200, rr.text)
        self.assertIs(bool(rr.json()["data"]["game_enabled"]), False)
        self.assertEqual(rr.json()["data"]["allowed"], [], "停止游戏后上报响应同样不放行")

        resp = self.client.post(status_url, headers=self.headers, json={"enabled": True})
        self.assertEqual(resp.status_code, 200, resp.text)
        self.assertEqual(resp.json()["message"], "已开启游戏")
        self.assertIs(bool(resp.json()["data"]["enabled"]), True)
        row = next(x for x in self.client.get("/v1/admin/native-menu/games", headers=self.headers,
                                              params={"state": "all"}).json()["data"] if x["game_id"] == gid)
        self.assertIs(bool(row["enabled"]), True)
        for fp, expect in ((fp1, ["f.toggle"]), (fp2, ["f.slider"])):
            e = _ent(fp)
            self.assertIs(bool(e["game_enabled"]), True)
            self.assertEqual(e["allowed"], expect, "重新开启后恢复各版本原有放行")

        miss = self.client.post("/v1/admin/native-menu/games/nm_no_such/status",
                                headers=self.headers, json={"enabled": True})
        self.assertEqual(miss.status_code, 404)

    def test_login_mode_two_states_off_and_account(self):
        """登录模式两态（off/account，无卡密）：默认免登录；切账号登录后列表/上报/授权都带 auth_mode，且不改动 allowed。"""
        gid = "nm_authmode_%d" % id(self)
        dev = "dev_" + "a" * 32
        r = self.client.post("/v1/native-menu/report", json={"device_id": dev, "manifest": _manifest(gid)})
        data = r.json()["data"]
        fp, vid = data["fingerprint"], data["version_id"]
        self.assertEqual(data["auth_mode"], "off", "默认应为免登录")
        self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid, headers=self.headers,
                         json={"allowed": ["f.toggle"]})

        def _row():
            return next(x for x in self.client.get("/v1/admin/native-menu/games", headers=self.headers,
                                                   params={"state": "all"}).json()["data"] if x["game_id"] == gid)

        def _ent():
            return self.client.get("/v1/native-menu/entitlement",
                                   params={"game_id": gid, "fingerprint": fp}).json()["data"]

        self.assertEqual(_row()["auth_mode"], "off")
        e = _ent()
        self.assertEqual(e["auth_mode"], "off")
        self.assertEqual(e["allowed"], ["f.toggle"])

        url = "/v1/admin/native-menu/games/%s/auth-mode" % gid
        self.assertEqual(self.client.post(url, json={"auth_mode": "account"}).status_code, 401)
        bad = self.client.post(url, headers=self.headers, json={"auth_mode": "card"})
        self.assertEqual(bad.status_code, 400, "新菜单无卡密模式，只允许 off / account")

        resp = self.client.post(url, headers=self.headers, json={"auth_mode": "account"})
        self.assertEqual(resp.status_code, 200, resp.text)
        self.assertEqual(resp.json()["message"], "已设为账号登录")
        self.assertEqual(resp.json()["data"]["auth_mode"], "account")

        self.assertEqual(_row()["auth_mode"], "account", "游戏列表应返回账号登录模式")
        e = _ent()
        self.assertEqual(e["auth_mode"], "account")
        self.assertEqual(e["allowed"], ["f.toggle"], "登录模式不改后台逐项放行，未登录门控在客户端")
        rr = self.client.post("/v1/native-menu/report", json={"device_id": dev, "manifest": _manifest(gid)})
        self.assertEqual(rr.json()["data"]["auth_mode"], "account")
        self.assertEqual(rr.json()["data"]["allowed"], ["f.toggle"])
        unk = self.client.get("/v1/native-menu/entitlement",
                              params={"game_id": gid, "fingerprint": "0" * 64}).json()["data"]
        self.assertEqual(unk["status"], "unknown")
        self.assertEqual(unk["auth_mode"], "account")

        # 与停止游戏互相独立：停止游戏清空 allowed，但登录模式保留；重新开启后不丢
        status_url = "/v1/admin/native-menu/games/%s/status" % gid
        self.client.post(status_url, headers=self.headers, json={"enabled": False})
        stopped = _ent()
        self.assertIs(bool(stopped["game_enabled"]), False)
        self.assertEqual(stopped["auth_mode"], "account")
        self.assertEqual(stopped["allowed"], [])
        self.client.post(status_url, headers=self.headers, json={"enabled": True})
        self.assertEqual(_ent()["allowed"], ["f.toggle"])

        back = self.client.post(url, headers=self.headers, json={"auth_mode": "off"})
        self.assertEqual(back.status_code, 200, back.text)
        self.assertEqual(back.json()["message"], "已设为免登录")
        self.assertEqual(_row()["auth_mode"], "off")
        self.assertEqual(_ent()["auth_mode"], "off")

        miss = self.client.post("/v1/admin/native-menu/games/nm_no_such/auth-mode",
                                headers=self.headers, json={"auth_mode": "account"})
        self.assertEqual(miss.status_code, 404)

    def test_canonical_fingerprint_stability(self):
        gid = "nm_canon_%d" % id(self)
        m1 = _manifest(gid)
        m2 = _manifest(gid)
        m2["tabs"][0]["sections"][0]["items"][0]["label"] = "改名"
        n1 = svc.normalize_manifest(m1)
        n2 = svc.normalize_manifest(m2)
        self.assertEqual(svc.manifest_fingerprint(n1), svc.manifest_fingerprint(svc.normalize_manifest(m1)))
        self.assertNotEqual(svc.manifest_fingerprint(n1), svc.manifest_fingerprint(n2))
        # 键顺序不影响规范串
        reordered = {"tabs": m1["tabs"], "versionLabel": m1["versionLabel"], "gameId": m1["gameId"],
                     "gameName": m1["gameName"], "schemaVersion": 1, "title": m1["title"], "subtitle": m1["subtitle"]}
        self.assertEqual(svc.canonical_json(svc.normalize_manifest(reordered)), svc.canonical_json(n1))
        # 只改名不算定义变化；改默认值算
        f1 = svc.derive_features(n1)[0]
        f2 = svc.derive_features(n2)[0]
        self.assertEqual(f1["signature"], f2["signature"])
        m3 = _manifest(gid)
        m3["tabs"][0]["sections"][0]["items"][0]["defaultValue"] = False
        f3 = svc.derive_features(svc.normalize_manifest(m3))[0]
        self.assertNotEqual(f1["signature"], f3["signature"])

    def test_input_and_bound_action_are_one_block(self):
        """只有 INPUT + 绑定它的 ACTION 合并成一个功能块（本地面板 7 块 / 8 item 的口径）。"""
        gid = "nm_inputblock_%d" % id(self)
        items = [
            _toggle("g.flag"),
            {"id": "g.input", "type": "INPUT", "label": "自定义参数", "description": "输入",
             "defaultValue": "", "maxLength": 32, "placeholder": "输入参数"},
            {"id": "g.apply", "type": "ACTION", "actionId": "gameplay.custom.apply",
             "label": "应用自定义参数", "description": "保存", "buttonLabel": "应用",
             "tone": "PRIMARY", "inputItemId": "g.input"},
        ]
        r = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "c" * 32,
                                                         "manifest": _manifest(gid, "v1", items)})
        self.assertEqual(r.status_code, 200, r.text)
        data = r.json()["data"]
        self.assertEqual(data["feature_count"], 2, "3 个 item 应按 2 个功能块计")
        vid = data["version_id"]
        d = self.client.get("/v1/admin/native-menu/versions/%d" % vid, headers=self.headers).json()["data"]
        self.assertEqual(d["feature_count"], 2)
        self.assertEqual(d["item_count"], 3)
        self.assertEqual(len(d["features"]), 3)
        self.assertEqual(len(d["blocks"]), 2)
        block = next(b for b in d["blocks"] if b["key"] == "g.input")
        self.assertEqual(block["type"], "INPUT")
        self.assertEqual(block["member_keys"], ["g.input", "g.apply"])
        self.assertEqual(len(block["members"]), 2)
        self.assertFalse(block["allowed"])

        # 放行必须两个 member key 都勾（整块）
        self.client.post("/v1/admin/native-menu/versions/%d/approve" % vid, headers=self.headers,
                         json={"allowed": ["g.flag", "g.input", "g.apply"]})
        e = self.client.get("/v1/native-menu/entitlement", params={"game_id": gid, "fingerprint": data["fingerprint"]})
        self.assertEqual(e.json()["data"]["feature_count"], 2)
        self.assertEqual(e.json()["data"]["allowed"], ["g.flag", "g.input", "g.apply"])
        d2 = self.client.get("/v1/admin/native-menu/versions/%d" % vid, headers=self.headers).json()["data"]
        self.assertTrue(next(b for b in d2["blocks"] if b["key"] == "g.input")["allowed"])

        # 只放开块内一个 key 时，整块不显示为已放行
        self.client.post("/v1/admin/native-menu/versions/%d/policies" % vid, headers=self.headers,
                         json={"allowed": ["g.input"]})
        d3 = self.client.get("/v1/admin/native-menu/versions/%d" % vid, headers=self.headers).json()["data"]
        self.assertFalse(next(b for b in d3["blocks"] if b["key"] == "g.input")["allowed"])

    def test_old_feature_json_without_input_item_id_still_groups(self):
        """旧版本 features_json 没有 inputItemId 时从 manifest_json 重算，兼容已上线那条。"""
        gid = "nm_oldjson_%d" % id(self)
        items = [
            {"id": "x.input", "type": "INPUT", "label": "自定义参数", "defaultValue": "", "maxLength": 8},
            {"id": "x.apply", "type": "ACTION", "actionId": "act.x.apply", "label": "应用",
             "buttonLabel": "应用", "inputItemId": "x.input"},
        ]
        r = self.client.post("/v1/native-menu/report", json={"device_id": "dev_" + "d" * 32,
                                                         "manifest": _manifest(gid, "v1", items)})
        vid = r.json()["data"]["version_id"]
        db = SessionLocal()
        try:
            row = db.query(NativeMenuVersion).filter(NativeMenuVersion.id == vid).first()
            import json as _json
            old = _json.loads(row.features_json)
            for item in old:
                item.pop("inputItemId", None)
            row.features_json = _json.dumps(old, ensure_ascii=False)
            db.commit()
        finally:
            db.close()
        d = self.client.get("/v1/admin/native-menu/versions/%d" % vid, headers=self.headers).json()["data"]
        self.assertEqual(d["feature_count"], 1)
        self.assertEqual(d["blocks"][0]["member_keys"], ["x.input", "x.apply"])

    def test_game_list_sorted_by_game_created_at_not_report_time(self):
        """游戏列表（新）按游戏创建时间倒序；同时间按 id 倒序，不受最近上报/菜单版本时间影响。"""
        prefix = "nm_sort_%d_" % id(self)
        base = utcnow()
        db = SessionLocal()
        try:
            db.add_all([
                NativeMenuGame(game_id=prefix + "old", name="排序旧游戏", enabled=True, auth_mode="off",
                               created_at=base - timedelta(days=3), last_reported_at=base),
                NativeMenuGame(game_id=prefix + "new", name="排序新游戏", enabled=True, auth_mode="off",
                               created_at=base - timedelta(days=1), last_reported_at=base - timedelta(days=10)),
                NativeMenuGame(game_id=prefix + "tie_a", name="排序同刻A", enabled=True, auth_mode="off",
                               created_at=base - timedelta(days=2), last_reported_at=base + timedelta(days=1)),
                NativeMenuGame(game_id=prefix + "tie_b", name="排序同刻B", enabled=True, auth_mode="off",
                               created_at=base - timedelta(days=2), last_reported_at=base - timedelta(days=5)),
            ])
            db.commit()
        finally:
            db.close()
        try:
            resp = self.client.get("/v1/admin/native-menu/games", headers=self.headers,
                                   params={"state": "all", "q": prefix, "page_size": 100})
            self.assertEqual(resp.status_code, 200, resp.text)
            got = [x["game_id"] for x in resp.json()["data"]]
            self.assertEqual(got, [prefix + "new", prefix + "tie_b", prefix + "tie_a", prefix + "old"])
        finally:
            db = SessionLocal()
            try:
                db.query(NativeMenuGame).filter(NativeMenuGame.game_id.like(prefix + "%")).delete(
                    synchronize_session=False)
                db.commit()
            finally:
                db.close()


if __name__ == "__main__":
    unittest.main(verbosity=2)
