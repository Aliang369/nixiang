#!/usr/bin/env bash
# Read-only backend readiness check for tldk. Never writes the production service.
set -euo pipefail

DEVICE_ID="dev_$(openssl rand -hex 16)"
RESP="$(curl -fsS "https://auth.xgmfyx.cn/v1/bootstrap?game_id=tldk&device_id=$DEVICE_ID")"
printf '%s' "$RESP" | python3 -c '
import json, sys
d = json.load(sys.stdin)["data"]
features = d.get("features") or []
ok = len(features) == 3 and "grant2" in d and bool(d.get("menu_enabled"))
print("features=%d %r" % (len(features), features))
print("grant2=%s menu_enabled=%s card_auth_enabled=%s" % (
    "grant2" in d, d.get("menu_enabled"), d.get("card_auth_enabled")))
if not ok:
    print("BLOCKED: backend must expose exactly 3 features, grant2, and menu_enabled=true")
    raise SystemExit(2)
print("PASS: tldk backend is ready")
'
