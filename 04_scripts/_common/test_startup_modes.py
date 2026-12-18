"""在临时仓库验证读写边界与 Windows 检查失败传播，不访问实际设备。"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


HERE = Path(__file__).resolve().parent


class StartupModes(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="startup test ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.common = self.root / "04_scripts/_common"
        self.common.mkdir(parents=True)
        for name in ("session_start.sh", "preflight.sh", "check_win_compat.sh"):
            shutil.copy(HERE / name, self.common)
        self.twin = self.root / "04_scripts/双机协作/twin_status.sh"
        self.twin.parent.mkdir()
        shutil.copy(HERE.parent / "双机协作/twin_status.sh", self.twin)
        (self.root / "AGENTS.md").write_text("twin_status", encoding="utf-8")
        self.docs = self.root / "10_docs/测试 游戏"
        self.stamp = self.root / "10_docs/_state/机器心跳/preflight_测试 游戏.stamp"
        self.session = self.common / "session_start.sh"
        self.pf = self.common / "preflight.sh"
        (self.common / "env.sh").write_text(
            'NIXIANG_ROOT="$PWD"\nNIXIANG_HOST=test\ntouch env-loaded\n'
            'md5() { echo 0123456789abcdef0123456789abcdef; }\n',
            encoding="utf-8")
        self.env = os.environ.copy()
        self.env.pop("NIXIANG_ROOT", None)
        self.env.pop("BASH_ENV", None)
        self.env["ADB"] = str(self.root / "fake-adb")
        adb = self.root / "fake-adb"
        adb.write_bytes(b"#!/bin/sh\necho \"$@\" >> device-calls\nexit 1\n")
        adb.chmod(0o755)

    def check(self, script, *args, rc=0):
        result = subprocess.run(
            ["bash", str(script.relative_to(self.root)), *args], cwd=self.root,
            env=self.env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            encoding="utf-8", errors="replace", timeout=25)
        self.assertEqual(result.returncode, rc, result.stdout)
        return result.stdout

    def fixture(self):
        self.docs.mkdir(parents=True)
        (self.docs / "台账.md").write_text("## 已成立\n", encoding="utf-8")
        (self.docs / "硬约束.md").write_text(
            "## A/B. 当前\n| 1 | A | 必须 | 「本轮原文」 | 生效 |\n"
            "## F. 历史与失效\n| 2 | 「不要显示此条」 | 已完成 |\n", encoding="utf-8")

    def test_read_only_is_not_prepare(self):
        self.check(self.session, self.docs.name, "--quiet", rc=1)
        self.check(self.session, self.docs.name, "--serial", "stub", rc=2)
        self.assertFalse(self.docs.exists())
        self.fixture()
        out = self.check(self.session, self.docs.name, "--read-only")
        self.assertIn("本轮原文", out)
        self.assertNotIn("不要显示此条", out)
        self.assertFalse((self.root / "env-loaded").exists())
        self.assertFalse(self.stamp.exists())
        self.assertFalse((self.root / "device-calls").exists())

    def test_prepare_requires_evidence(self):
        self.check(self.session, self.docs.name, "--prepare", rc=1)
        self.assertTrue((self.docs / "台账.md").exists())
        self.assertFalse(self.stamp.exists())
        hc = self.docs / "硬约束.md"
        hc.write_text("## A/B. 当前\n## F. 历史\n| 1 | 「旧」 |\n", encoding="utf-8")
        self.check(self.session, self.docs.name, "--prepare", rc=1)
        self.assertFalse(self.stamp.exists())
        hc.write_text("## A/B. 当前\n| 1 | B | 必须 | 「仅本轮」 |\n", encoding="utf-8")
        self.check(self.session, self.docs.name, "--prepare", "--quiet")
        self.assertIn("hard_constraints_md5=0123456789abcdef0123456789abcdef",
                      self.stamp.read_text(encoding="utf-8"))
        self.assertFalse((self.root / "device-calls").exists())

    def test_twin_read_only(self):
        subprocess.run(["git", "init", "-q"], cwd=self.root, check=True)
        self.env["NIXIANG_REQUIRE_DEVICE"] = "1"
        self.check(self.twin, "--read-only")
        self.check(self.twin, "--read-only", "--require-device", rc=1)
        self.assertFalse((self.root / "10_docs").exists())

    def test_strict_checks_paths_with_spaces(self):
        target = self.root / "中文 空格.sh"
        target.write_bytes(b"echo portable\n")
        self.check(self.pf, "--strict-win", target.name)
        target.write_bytes(b"echo /opt/homebrew\n")
        self.check(self.pf, target.name)
        self.check(self.pf, "--strict-win", target.name, rc=1)
        self.check(self.pf, "--strict-win", rc=2)


if __name__ == "__main__":
    unittest.main()
