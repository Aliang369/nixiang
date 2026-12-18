"""后台设置「使用条款」配置接口 —— 离线回归（2026-12-18）。"""
from __future__ import annotations

import os
import sys
import tempfile
import unittest

_TMP = tempfile.mkdtemp(prefix="auth-terms-test-")
os.environ.setdefault("DATABASE_URL", "sqlite:///%s/t.db" % _TMP)
os.environ.setdefault("SECRET_KEY", "test-secret")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from _grant_testkey import make_test_key  # noqa: E402

os.environ.setdefault("GRANT_RSA_KEY_PATH", make_test_key(_TMP))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi.testclient import TestClient  # noqa: E402

from app.database import SessionLocal  # noqa: E402
from app.main import app  # noqa: E402
from app.models import TermsConfig  # noqa: E402
from app.security import create_admin_token  # noqa: E402


class TermsConfigTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.client = TestClient(app)
        cls.client.__enter__()
        cls.headers = {"Authorization": "Bearer " + create_admin_token("admin")}

    @classmethod
    def tearDownClass(cls):
        cls.client.__exit__(None, None, None)

    def test_terms_defaults_save_validation_and_public_read(self):
        # 初始：公共接口返回默认文案（与客户端内置一致）
        r = self.client.get("/v1/native-menu/terms")
        self.assertEqual(r.status_code, 200, r.text)
        d = r.json()["data"]
        self.assertEqual(d["title"], "星光游戏社区-条款")
        self.assertEqual(d["subtitle"], "请勿破坏游戏平衡-仅供内部测试-违规后果自负")
        self.assertEqual(d["highlight"], "此程序仅供交流学习")
        self.assertEqual(d["email"], "9484571@qq.com")
        self.assertEqual(len(d["lines"]), 5)
        # 后台接口需要管理员
        self.assertEqual(self.client.get("/v1/admin/native-menu/terms").status_code, 401)
        adm = self.client.get("/v1/admin/native-menu/terms", headers=self.headers)
        self.assertEqual(adm.status_code, 200, adm.text)
        self.assertEqual(adm.json()["defaults"]["email"], "9484571@qq.com")
        # 保存自定义文案
        payload = {
            "title": "测试社区-条款",
            "subtitle": "测试副标题",
            "highlight": "测试首行",
            "lines": ["第一条", "第二条", "第三条"],
            "email": "support@example.com",
        }
        sv = self.client.post("/v1/admin/native-menu/terms", headers=self.headers, json=payload)
        self.assertEqual(sv.status_code, 200, sv.text)
        self.assertEqual(sv.json()["message"], "使用条款配置已保存")
        d2 = self.client.get("/v1/native-menu/terms").json()["data"]
        self.assertEqual(d2["title"], "测试社区-条款")
        self.assertEqual(d2["subtitle"], "测试副标题")
        self.assertEqual(d2["highlight"], "测试首行")
        self.assertEqual(d2["lines"], ["第一条", "第二条", "第三条"])
        self.assertEqual(d2["email"], "support@example.com")
        self.assertTrue(d2["is_custom"])
        db = SessionLocal()
        try:
            row = db.query(TermsConfig).filter(TermsConfig.id == 1).one()
            self.assertEqual(row.body, "第一条\n第二条\n第三条")
        finally:
            db.close()
        # 校验：空标题 / 空正文 / 邮箱格式 / 行数上限 / 单行过长
        bad_cases = [
            dict(payload, title="  "),
            dict(payload, highlight=""),
            dict(payload, lines=["", "  "]),
            dict(payload, email="not-an-email"),
            dict(payload, lines=["行"] * 9),
            dict(payload, lines=["长" * 161]),
        ]
        for bad in bad_cases:
            rr = self.client.post("/v1/admin/native-menu/terms", headers=self.headers, json=bad)
            self.assertEqual(rr.status_code, 400, str(bad)[:40] + " -> " + rr.text)
        # 失败不覆盖已保存配置
        d3 = self.client.get("/v1/native-menu/terms").json()["data"]
        self.assertEqual(d3["title"], "测试社区-条款")
