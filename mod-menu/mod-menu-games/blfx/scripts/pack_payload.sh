#!/usr/bin/env bash
# 爆裂防线 blfx 私有 payload：Guard v2 finalize（schema 2 签名 + pin 资产 + 自动登记）+ XGYX cargo
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BLFX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BLFX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python3}"
P="$BLFX/build/payload"
for f in "$P/menu.apk" "$P/libblfx_hook.so" "$P/libstarryguard.so" "$BLFX/build/guard/state.json"; do
  [ -s "$f" ] || { echo "ERROR: missing $f (run build_payload first)" >&2; exit 1; }
done
w() { cygpath -m "$1"; }
"$PY" "$(w "$NIXIANG/mod-menu/tools/pack_guard_payload.py")" \
  --game-dir "$(w "$BLFX")" --game-id blfx --package com.muyegame.blfx --version 1.0.0 \
  --menu-apk "$(w "$P/menu.apk")" --hook-so "$(w "$P/libblfx_hook.so")" --hook-name libblfx_hook.so \
  --guard-so "$(w "$P/libstarryguard.so")" \
  --cargo-out "$(w "$P/cargo.bin")" --pin-out "$(w "$P/starry_guard_pin.json")"
for f in "$P/cargo.bin" "$P/starry_guard_pin.json" "$BLFX/build/guard/registered.json"; do
  [ -s "$f" ] || { echo "ERROR: pack produced no $f" >&2; exit 1; }
done
"$PY" - "$(w "$BLFX/build/guard/registered.json")" <<'PY'
import json, sys
d = json.load(open(sys.argv[1], encoding='utf-8'))
assert d.get('registered') is True, 'backend guard build registration not confirmed: %r' % d
print('[pack_payload] registered=true core_build_id=%s' % d.get('core_build_id'))
PY
