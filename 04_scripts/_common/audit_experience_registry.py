#!/usr/bin/env python3
"""Audit the structured metadata of experience cards.

Legacy cards without frontmatter are reported as legacy (not failed); new cards
based on `10_docs/_templates/经验候选卡.md` must carry the required registry
fields **including `class`** (tech / policy).

class 语义（模板 §0）：`tech` 证据齐可由优化会话自动合并；`policy` 改的是用户长期
偏好/项目硬约束/授权边界/门禁强度，**只能由用户当轮指令驱动**，脚本无法验证指令
真伪，故除格式校验外还给 `manual-review` 提示，要求人工确认。
"""
import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

REQUIRED = ("experience_id", "status", "class", "scope", "source", "evidence", "targets")
STATUSES = {"candidate", "approved", "merged", "rejected", "stale"}
CLASSES = {"tech", "policy"}
APPROVAL_REQUIRED = {"approved", "merged"}
# policy 类升格必须能指回用户指令；可校验格式只有两种：
#   m00001           —— 会话消息号
#   m00001@2026-10-27 —— 消息号 + 会话日期（同日多会话时用）
POLICY_APPROVAL_RE = re.compile(r"^m\d{4,5}(?:@\d{4}-\d{2}-\d{2})?$")
ID_RE = re.compile(r"^exp-[0-9]{8}-[a-z0-9]+(?:-[a-z0-9]+)*$")
MANUAL_REVIEW = "policy 类升格需人工复核：确认 approval_ref 指向的消息确为用户当轮指令（脚本不能验证真伪）"


def archived_file(root, value):
    """历史证据固定到完整提交和文件；不允许分支、目录或相对跳转。"""
    match = re.fullmatch(r"git:([0-9a-f]{40}):([^\r\n]+)", value)
    if not match or any(p in ('', '.', '..') for p in match[2].split('/')):
        return False
    try:
        result = subprocess.run(
            ['git', '--no-pager', '-C', str(root), 'cat-file', '-t',
             f'{match[1]}^{{commit}}:{match[2]}'], capture_output=True, timeout=5)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return result.returncode == 0 and result.stdout.strip() == b'blob'


def resolve_ref(root, value):
    value = value.strip().strip("`")
    path_text = value.split("#", 1)[0]
    if not path_text or "://" in path_text or path_text.startswith("mailto:"):
        return None
    path = Path(path_text)
    return path if path.is_absolute() else root / path


def root_for_card(path):
    # .../10_docs/_templates/<card>.md -> repository root
    return path.resolve().parents[2]


def cards(root):
    directory = root / "10_docs" / "_templates"
    return sorted(p for p in directory.glob("经验*.md") if p.name != "经验候选卡.md")


def frontmatter(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or lines[0].strip() != "---":
        return None
    try:
        end = lines.index("---", 1)
    except ValueError:
        return None
    values = {}
    for line in lines[1:end]:
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        if ":" not in line:
            return {"_error": f"无法解析 frontmatter 行: {line}"}
        key, value = line.split(":", 1)
        values[key.strip()] = value.strip().strip('"\'')
    return values


def audit_class(data, issues, warnings):
    """class 必填且只能是 tech / policy —— 现代卡缺字段不得静默通过。"""
    kind = (data.get("class") or "").strip()
    if not kind:
        issues.append("缺少 class（新格式卡必须写 class: tech 或 class: policy，见模板 §0）")
        return None
    if kind not in CLASSES:
        issues.append(f"class 无效: {kind}（只能是 tech / policy）")
        return None
    return kind


def audit_policy_approval(data, kind, issues, warnings):
    """policy 类：approved / merged 必须有可校验的用户指令引用，且留人工复核提示。"""
    if kind != "policy":
        return
    status = data.get("status")
    if status not in APPROVAL_REQUIRED:
        return
    ref = (data.get("approval_ref") or "").strip()
    if not ref:
        issues.append(f"policy 类 {status} 必须有 approval_ref（可校验格式：m00001 或 m00001@2026-10-27）")
    elif not POLICY_APPROVAL_RE.fullmatch(ref):
        issues.append(f"approval_ref 格式无效: {ref}（只接受 m00001 或 m00001@2026-10-27；"
                      "「用户说过」「已批准」等散文不算可校验引用）")
    else:
        warnings.append(MANUAL_REVIEW)


def audit(path):
    data = frontmatter(path)
    if data is None:
        return {"path": str(path), "status": "legacy", "issues": [], "warnings": []}
    issues = []
    warnings = []
    if "_error" in data:
        issues.append(data["_error"])
        return {"path": str(path), "status": "invalid", "issues": issues, "warnings": warnings}
    missing = [key for key in REQUIRED if not data.get(key)]
    issues.extend(f"缺少 {key}" for key in missing if key != "class")
    kind = audit_class(data, issues, warnings)
    if data.get("status") not in STATUSES:
        issues.append(f"status 无效: {data.get('status', '<missing>')}")
    if data.get("experience_id") and not ID_RE.fullmatch(data["experience_id"]):
        issues.append(f"experience_id 格式无效: {data['experience_id']}")
    for key in ("source", "evidence", "targets"):
        if data.get(key):
            if key in ('source', 'evidence') and data[key].startswith('git:'):
                if not archived_file(root_for_card(path), data[key]):
                    issues.append(f"{key} 历史证据无法解析: {data[key]}")
                continue
            target = resolve_ref(root_for_card(path), data[key])
            if target is not None and not target.exists():
                issues.append(f"{key} 不存在: {data[key]}")
    if data.get("status") in APPROVAL_REQUIRED and not data.get("approved_by"):
        issues.append(f"{data['status']} 状态必须有 approved_by")
    if data.get("status") == "merged":
        commit = data.get("merged_commit", "")
        if not commit:
            issues.append("merged 状态必须有 merged_commit")
        else:
            try:
                subprocess.run(["git", "-C", str(root_for_card(path)), "cat-file", "-e", f"{commit}^{{commit}}"],
                               check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            except (OSError, subprocess.CalledProcessError):
                issues.append(f"merged_commit 不是当前仓库可解析的 commit: {commit}")
    audit_policy_approval(data, kind, issues, warnings)
    targets = data.get("targets", "")
    if targets and targets.lower() in {"none", "无", "待定"}:
        issues.append("targets 不能使用占位值")
    return {"path": str(path), "status": "ok" if not issues else "invalid",
            "issues": issues, "warnings": warnings}


def audit_registry(root):
    results = [audit(path) for path in cards(root)]
    id_paths = {}
    for item in results:
        data = frontmatter(Path(item["path"]))
        if data and data.get("experience_id"):
            id_paths.setdefault(data["experience_id"], []).append(item)
    for identity, entries in id_paths.items():
        if len(entries) > 1:
            for item in entries:
                item["issues"].append(f"重复 experience_id: {identity}")
                item["status"] = "invalid"
    invalid = [item for item in results if item["status"] == "invalid"]
    return {"cards": len(results), "legacy": sum(x["status"] == "legacy" for x in results),
            "invalid": len(invalid),
            "manual_review": sum(1 for x in results if x.get("warnings")), "results": results}


def main(argv=None):
    parser = argparse.ArgumentParser(description="审计经验卡生命周期元数据")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--json", action="store_true", dest="as_json")
    args = parser.parse_args(argv)
    payload = audit_registry(args.root)
    invalid = [item for item in payload["results"] if item["status"] == "invalid"]
    if args.as_json:
        print(json.dumps(payload, ensure_ascii=False, indent=2))
    else:
        print(f"经验卡审计: cards={payload['cards']} legacy={payload['legacy']} "
              f"invalid={payload['invalid']} manual_review={payload['manual_review']}")
        for item in invalid:
            print(f"FAIL {item['path']}: {'; '.join(item['issues'])}")
        for item in payload["results"]:
            for warning in item.get("warnings", []):
                print(f"REVIEW {item['path']}: {warning}")
    return 1 if invalid else 0


if __name__ == "__main__":
    sys.exit(main())
