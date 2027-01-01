#!/usr/bin/env python3
"""Offline tests for delivery manifest generation using disposable Git repositories."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import delivery_manifest as dm


class DeliveryManifestTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="delivery-manifest-",
                                                dir=dm.repo_root() / ".tmp")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        subprocess.run(["git", "init", "-q", str(self.root)], check=True)
        subprocess.run(["git", "-C", str(self.root), "config", "user.email", "test@example.invalid"], check=True)
        subprocess.run(["git", "-C", str(self.root), "config", "user.name", "Test"], check=True)
        state = {
            "game": "Demo", "version": "1.2", "params": {"package": "com.example.demo"},
            "stages": [{"id": "build", "status": "done", "artifacts": {"out/demo.apk": {"md5": "ignored"}}}]
        }
        (self.root / "04_scripts/Demo").mkdir(parents=True)
        (self.root / "04_scripts/Demo/pipeline.json").write_text(json.dumps(state), encoding="utf-8")
        (self.root / "out").mkdir()
        (self.root / "out/demo.apk").write_bytes(b"test-apk")
        subprocess.run(["git", "-C", str(self.root), "add", "-A"], check=True)
        subprocess.run(["git", "-C", str(self.root), "commit", "-qm", "fixture"], check=True)

    def test_generated_manifest_records_git_and_apk_hashes(self):
        data = dm.build_manifest(self.root, "Demo")
        self.assertEqual(data["game"], "Demo")
        self.assertEqual(data["version"], "1.2")
        self.assertEqual(data["package"], "com.example.demo")
        self.assertEqual(data["source_commit"], subprocess.check_output(
            ["git", "-C", str(self.root), "rev-parse", "HEAD"], text=True).strip())
        self.assertEqual(data["apk"]["sha256"], dm.sha256(self.root / "out/demo.apk"))
        self.assertEqual(data["apk"]["size"], 8)

    def test_unknown_game_fails(self):
        with self.assertRaises(ValueError):
            dm.build_manifest(self.root, "Missing")

    def test_foreign_machine_absolute_path_maps_to_repo(self):
        p = dm.resolve_path(self.root, "/Users/test/Documents/nixiang/out/demo.apk")
        self.assertEqual(p, self.root / "out/demo.apk")


class DeliverySummaryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="delivery-summary-",
                                                dir=dm.repo_root() / ".tmp")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.state_path = self.root / "04_scripts/Demo/pipeline.json"
        self.state_path.parent.mkdir(parents=True)
        self.apk = self.root / "out/demo.apk"
        self.apk.parent.mkdir()
        self.apk.write_bytes(b"synthetic artifact")
        self.state = {
            "game": "Demo", "version": "1.2",
            "params": {"package": "com.example.demo"},
            "stages": [{"id": "build", "status": "done",
                        "artifacts": {"out/demo.apk": {"md5": dm.md5(self.apk)}}}],
        }
        self.save_state()
        patcher = mock.patch.object(dm, "git", side_effect=self.read_only_git)
        self.git = patcher.start()
        self.addCleanup(patcher.stop)

    def read_only_git(self, root, *args):
        self.assertEqual(root, self.root)
        self.assertEqual(args, ("rev-parse", "HEAD"))
        return "fixture-commit"

    def save_state(self):
        self.state_path.write_text(json.dumps(self.state), encoding="utf-8")

    def manifest(self):
        return dm.build_manifest(self.root, "Demo", read_only=True)

    def snapshot(self):
        return {p.relative_to(self.root).as_posix(): (p.read_bytes(), p.stat().st_mtime_ns)
                for p in self.root.rglob("*") if p.is_file()}

    def test_hashes_each_unique_artifact_once(self):
        self.state["stages"].append({
            "id": "verify", "status": "done",
            "artifacts": {"out/../out/demo.apk": {"md5": dm.md5(self.apk)}},
        })
        self.save_state()
        with mock.patch.object(dm, "file_fingerprints", wraps=dm.file_fingerprints) as hashes:
            data = self.manifest()
        self.assertEqual(hashes.call_count, 1)
        self.assertEqual(data["apk"]["sha256"],
                         hashlib.sha256(self.apk.read_bytes()).hexdigest())
        self.assertIsNone(data["source_tree"])

    def test_ambiguous_apk_requires_explicit_declared_candidate(self):
        other = self.root / "out/other.apk"
        other.write_bytes(b"other synthetic artifact")
        self.state["stages"][0]["artifacts"]["out/other.apk"] = {"md5": dm.md5(other)}
        for declared, expected in ((None, None), ("out/demo.apk", "out/demo.apk"),
                                   ("out/unregistered.apk", None)):
            with self.subTest(declared=declared):
                self.state["params"]["delivery_apk"] = declared
                self.save_state()
                data = self.manifest()
                self.assertEqual(data["apk"]["path"] if data["apk"] else None, expected)
                if expected is None:
                    self.assertIn("unambiguous_delivery_apk", dm.build_summary(data)["missing"])

    def test_historical_acceptance_is_not_current_delivery_evidence(self):
        self.state["params"]["user_manual_acceptance"] = "pass"
        self.save_state()
        before = self.snapshot()
        summary = dm.build_summary(self.manifest())
        self.assertEqual(summary["status"], "NOT_PROVEN")
        self.assertFalse(summary["next"]["deliverable"])
        self.assertIn("bound_l3_acceptance", summary["missing"])
        self.assertEqual(self.snapshot(), before)

    def test_changed_and_missing_delivery_artifact_fail(self):
        self.assertEqual(dm.build_summary(self.manifest())["status"], "NOT_PROVEN")
        self.apk.write_bytes(b"different artifact")
        changed = dm.build_summary(self.manifest())
        self.assertEqual(changed["status"], "FAIL")
        self.assertEqual(changed["changed_artifacts"], ["out/demo.apk"])
        self.apk.unlink()
        missing = dm.build_summary(self.manifest())
        self.assertEqual(missing["status"], "FAIL")
        self.assertIn("delivery_apk_file", missing["missing"])

    def test_summary_command_never_writes_files_or_git_objects(self):
        before = self.snapshot()
        output = io.StringIO()
        with mock.patch.object(dm, "repo_root", return_value=self.root), \
                contextlib.redirect_stdout(output):
            code = dm.main(["--game", "Demo", "--summary"])
        self.assertEqual(code, 0)
        self.assertEqual(json.loads(output.getvalue())["status"], "NOT_PROVEN")
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(self.git.call_count, 1)

    def test_check_command_remains_read_only(self):
        output = self.root / "manifest.json"
        output.write_text(json.dumps(self.manifest()), encoding="utf-8")
        before = self.snapshot()
        with mock.patch.object(dm, "repo_root", return_value=self.root), \
                contextlib.redirect_stdout(io.StringIO()):
            code = dm.main(["--game", "Demo", "--check", "--output", str(output)])
        self.assertEqual(code, 0)
        self.assertEqual(self.snapshot(), before)


if __name__ == "__main__":
    unittest.main()
