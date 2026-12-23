#!/usr/bin/env bash
# byzc private payload: Guard v2 finalize/register + XGYX cargo + pin asset.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BYZC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BYZC/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
PAYLOAD="$BYZC/build/payload"
for f in "$PAYLOAD/menu.apk" "$PAYLOAD/libbyzc_hook.so" "$PAYLOAD/libstarryguard.so"; do
  [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$BYZC" --game-id byzc --package com.happyelements.silverpalace --version 1.0.0 \
  --menu-apk "$PAYLOAD/menu.apk" --hook-so "$PAYLOAD/libbyzc_hook.so" --hook-name libbyzc_hook.so \
  --guard-so "$PAYLOAD/libstarryguard.so" \
  --cargo-out "$PAYLOAD/cargo.bin" --pin-out "$PAYLOAD/starry_guard_pin.json"
echo "[pack_payload] done cargo=$PAYLOAD/cargo.bin pin=$PAYLOAD/starry_guard_pin.json"
