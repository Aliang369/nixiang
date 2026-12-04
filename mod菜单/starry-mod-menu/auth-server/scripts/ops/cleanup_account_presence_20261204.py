#!/usr/bin/env python3
"""一次性清理：把已无有效会话的 account 在线行降级为游客（2026-12-04）。

背景：账号单设备登录只撤销 session_tokens，旧设备的 online_presence 仍是
identity=account，会被看板继续算成「账号在线设备」。本脚本把
「identity=account 但没有任何未撤销且未过期会话」的行降级为 guest 并清空
wp_user_id，保留 last_seen_at / created_at 作为设备在线事实。

只处理 online_presence，不删除 auth_events 登录记录。

用法（在 auth-server 目录）：
    .venv/bin/python scripts/ops/cleanup_account_presence_20261204.py --dry-run
    .venv/bin/python scripts/ops/cleanup_account_presence_20261204.py --apply
"""
from __future__ import annotations

import argparse
import sys
from datetime import timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from app.database import SessionLocal  # noqa: E402
from app.models import OnlinePresence, SessionToken  # noqa: E402
from app.security import utcnow  # noqa: E402


def _aware(value):
    if value is not None and value.tzinfo is None:
        return value.replace(tzinfo=timezone.utc)
    return value


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true", help="真正执行更新（默认 dry-run）")
    parser.add_argument("--dry-run", action="store_true", help="只打印清单，不写库（默认行为）")
    parser.add_argument(
        "--report",
        default=str(ROOT / "backups" / "account_presence_cleanup_20261204.txt"),
        help="apply 时写出的明细报告路径",
    )
    args = parser.parse_args()

    db = SessionLocal()
    try:
        now = utcnow()
        active = {
            (int(s.wp_user_id), s.game_id, s.device_id)
            for s in db.query(SessionToken)
            .filter(SessionToken.revoked.is_(False))
            .all()
            if s.wp_user_id and _aware(s.expires_at) and _aware(s.expires_at) > now
        }
        rows = (
            db.query(OnlinePresence)
            .filter(
                OnlinePresence.identity == "account",
                OnlinePresence.wp_user_id.isnot(None),
            )
            .order_by(OnlinePresence.wp_user_id, OnlinePresence.game_id, OnlinePresence.device_id)
            .all()
        )
        stale = [
            r
            for r in rows
            if (int(r.wp_user_id), r.game_id, r.device_id) not in active
        ]

        by_uid: dict[int, int] = {}
        for r in stale:
            by_uid[int(r.wp_user_id)] = by_uid.get(int(r.wp_user_id), 0) + 1

        print("[cleanup] account presence rows:", len(rows))
        print("[cleanup] active sessions:", len(active))
        print("[cleanup] stale rows:", len(stale), "uids:", len(by_uid))
        for uid in sorted(by_uid):
            print("  uid=%s stale=%s" % (uid, by_uid[uid]))

        if not stale:
            print("[cleanup] nothing to do")
            return 0
        if not args.apply:
            print("[cleanup] dry-run：未写库。确认后加 --apply")
            return 0

        # 先快照原始归属：bulk update + commit 后 ORM 对象会过期，wp_user_id 会读成 None
        report_rows = [
            (r.id, r.wp_user_id, r.game_id, r.device_id) for r in stale
        ]
        ids = [row[0] for row in report_rows]
        db.query(OnlinePresence).filter(OnlinePresence.id.in_(ids)).update(
            {"identity": "guest", "wp_user_id": None},
            synchronize_session=False,
        )
        db.commit()

        report = Path(args.report)
        report.parent.mkdir(parents=True, exist_ok=True)
        with report.open("w", encoding="utf-8") as fh:
            fh.write("# account presence cleanup 2026-12-04\n")
            fh.write("# id\twp_user_id\tgame_id\tdevice_id\n")
            for row in report_rows:
                fh.write("%s\t%s\t%s\t%s\n" % row)
        print("[cleanup] updated:", len(ids), "report:", report)
        return 0
    finally:
        db.close()


if __name__ == "__main__":
    raise SystemExit(main())
