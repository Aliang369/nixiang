#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
CYHDXY="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$CYHDXY/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
P="$CYHDXY/build/payload"
for f in menu.apk libcyhdxy_hook.so libstarryguard.so; do
  [ -s "$P/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
done
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$CYHDXY" --game-id cyhdxy --package com.actgames.bbee --version 1.0.0 \
  --menu-apk "$P/menu.apk" --hook-so "$P/libcyhdxy_hook.so" --hook-name libcyhdxy_hook.so \
  --guard-so "$P/libstarryguard.so" --cargo-out "$P/cargo.bin" --pin-out "$P/starry_guard_pin.json"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$P/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$P/$f") B md5=$(md5sum "$P/$f" | awk '{print $1}')"
done