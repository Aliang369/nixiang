#!/usr/bin/env python3
"""Generate and validate the machine-generated delivery manifest.

The manifest is a record of the pipeline state and hashes at archive-close time;
it is not a hand-maintained status document.
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path


def repo_root():
    return Path(__file__).resolve().parents[2]


def resolve_path(root, value):
    p = Path(value)
    if p.is_file():
        return p
    # pipeline.json may contain the other machine's absolute /Users/... path.
    marker = "/nixiang/"
    text = value.replace("\\", "/")
    if marker in text:
        candidate = root / text.split(marker, 1)[1]
        if candidate.exists():
            return candidate
    if not p.is_absolute():
        return root / p
    return p


def sha256(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def md5(path):
    h = hashlib.md5()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def rel(root, value):
    p = resolve_path(root, value)
    try:
        return p.resolve().relative_to(root.resolve()).as_posix()
    except ValueError:
        return value


def git(root, *args):
    return subprocess.check_output(["git", "--no-pager", "--no-optional-locks",
                                    "-C", str(root), *args], text=True).strip()


def file_fingerprints(path):
    """Compute both compatibility and current content fingerprints in one read."""
    md5_digest, sha_digest = hashlib.md5(), hashlib.sha256()
    with path.open("rb") as stream:
        before = os.fstat(stream.fileno())
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            md5_digest.update(chunk)
            sha_digest.update(chunk)
        after = os.fstat(stream.fileno())
    signature = lambda stat: (stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns)
    if signature(before) != signature(after) or signature(after) != signature(path.stat()):
        raise ValueError(f"计算指纹期间输入变化: {path}")
    return {"size": after.st_size, "md5": md5_digest.hexdigest(),
            "sha256": sha_digest.hexdigest()}


def build_manifest(root, game, *, read_only=False):
    if not game or game in (".", "..") or "/" in game or "\\" in game:
        raise ValueError("游戏名必须是单个目录名")
    state_path = root / "04_scripts" / game / "pipeline.json"
    if not state_path.is_file():
        raise ValueError(f"缺少管线状态文件: {state_path}")
    state_bytes = state_path.read_bytes()
    data = json.loads(state_bytes.decode("utf-8"))
    stages = data.get("stages", [])
    done = [s for s in stages if s.get("status") == "done"]
    candidates = {}
    fingerprints = {}

    def hashes(path):
        key = path.resolve()
        if key not in fingerprints:
            fingerprints[key] = file_fingerprints(path)
        return fingerprints[key]

    for stage in done:
        for value in (stage.get("artifacts") or {}):
            if value.lower().endswith(".apk"):
                candidates[resolve_path(root, value).resolve()] = value
    declared = (data.get("params") or {}).get("delivery_apk")
    if declared:
        apk = candidates.get(resolve_path(root, declared).resolve())
    else:
        apk = next(iter(candidates.values())) if len(candidates) == 1 else None
    apk_record = None
    if apk:
        p = resolve_path(root, apk)
        apk_record = {"path": rel(root, apk), "available": p.is_file()}
        if p.is_file():
            apk_record.update(hashes(p))

    artifacts = []
    for stage in done:
        for value, record in (stage.get("artifacts") or {}).items():
            p = resolve_path(root, value)
            item = {"stage": stage.get("id"), "path": rel(root, value),
                    "recorded_md5": record.get("md5"), "available": p.is_file()}
            if p.is_file():
                current = hashes(p)
                item["current_md5"] = current["md5"]
                item["current_sha256"] = current["sha256"]
                item["matches_recorded_md5"] = item["current_md5"] == record.get("md5")
            artifacts.append(item)

    return {
        "schema": 1,
        "generated_by": "04_scripts/_common/delivery_manifest.py",
        "generated_at": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "game": game,
        "version": data.get("version"),
        "package": (data.get("params") or {}).get("package"),
        "pipeline_state": rel(root, str(state_path)),
        "pipeline_sha256": hashlib.sha256(state_bytes).hexdigest(),
        "pipeline_status": {s.get("id"): s.get("status") for s in stages},
        "source_commit": git(root, "rev-parse", "HEAD"),
        # Queries must not write Git tree objects; archive generation keeps its existing contract.
        "source_tree": None if read_only else git(root, "write-tree"),
        "apk": apk_record,
        "apk_candidates": [rel(root, value) for value in candidates.values()],
        "artifacts": artifacts,
        "not_proven": ["manifest 只汇总管线与文件指纹；运行证据/NOT PROVEN 需由归档文档人工明确记录"],
        "closure": {"staged_scope_checked": None, "generated_at_archive_close": None},
    }


def build_summary(manifest):
    """Summarize existing evidence without promoting historical done states to acceptance."""
    apk = manifest["apk"]
    changed = [item["path"] for item in manifest["artifacts"]
               if item.get("matches_recorded_md5") is False]
    missing = ["bound_runtime_evidence", "bound_l3_acceptance"]
    if apk is None:
        missing.append("unambiguous_delivery_apk")
    elif not apk["available"]:
        missing.append("delivery_apk_file")
    states = list(manifest["pipeline_status"].values())
    return {
        "schema_version": 1, "kind": "delivery_summary",
        "status": "FAIL" if changed or (apk and not apk["available"]) else "NOT_PROVEN",
        "scope": {"game": manifest["game"], "version": manifest["version"],
                  "input_fingerprint": manifest["pipeline_sha256"]},
        "facts": {"declared_package": manifest["package"], "apk": apk,
                  "apk_candidates": manifest["apk_candidates"],
                  "stage_counts": {str(state): states.count(state) for state in set(states)}},
        "evidence": [{"path": manifest["pipeline_state"],
                      "sha256": manifest["pipeline_sha256"]}],
        "warnings": ["包名和版本来自项目声明，不等于从包内解析；摘要不证明运行验收或当前授权",
                     "分类、保护标签与环境兼容性未在此查询中核验，不自动推断"],
        "missing": missing, "changed_artifacts": changed, "reused": False,
        "next": {"deliverable": False, "detail": manifest["pipeline_state"]},
    }


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True)
    ap.add_argument("--output")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--summary", action="store_true", help="只读输出精简 JSON，不写文件或 Git 对象")
    args = ap.parse_args(argv)
    if args.summary and args.output:
        ap.error("--summary 是只读查询，不能指定 --output")
    root = repo_root()
    output = Path(args.output) if args.output else root / "10_docs" / args.game / "delivery_manifest.json"
    if not output.is_absolute():
        output = root / output
    try:
        manifest = build_manifest(root, args.game, read_only=args.check or args.summary)
    except (OSError, ValueError, subprocess.CalledProcessError, json.JSONDecodeError) as exc:
        print(f"ERROR: 生成交付 manifest 失败: {exc}", file=sys.stderr)
        return 1
    if args.summary:
        summary = build_summary(manifest)
        print(json.dumps(summary, ensure_ascii=False, separators=(",", ":")))
        return 1 if summary["status"] == "FAIL" else 0
    if args.check:
        if not output.is_file():
            print(f"ERROR: 缺少交付 manifest: {output}", file=sys.stderr)
            return 1
        old = json.loads(output.read_text(encoding="utf-8"))
        for key in ("game", "version", "package", "pipeline_status", "apk", "artifacts"):
            if old.get(key) != manifest.get(key):
                print(f"ERROR: manifest 已过期，字段不一致: {key}", file=sys.stderr)
                return 1
        print(f"PASS: delivery manifest {output}")
        return 0
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"生成交付 manifest: {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
