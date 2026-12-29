#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ZJMC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$ZJMC/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${ZJMC_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$ZJMC" --game-id zjmc --package com.TeaMelo.DungeonChasers --version 1.0.0 \
  --menu-apk "$ZJMC/build/payload/menu.apk" \
  --hook-so "$ZJMC/build/payload/libzjmc_hook.so" \
  --hook-name libzjmc_hook.so \
  --guard-so "$ZJMC/build/payload/libstarryguard.so" \
  --cargo-out "$ZJMC/build/payload/cargo.bin" \
  --pin-out "$ZJMC/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$ZJMC/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$ZJMC/build/payload/$f") B"
done
