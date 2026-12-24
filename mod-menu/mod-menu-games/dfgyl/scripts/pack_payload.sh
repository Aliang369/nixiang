#!/usr/bin/env bash
# 打包东方归言录私有 XGYX 载荷；默认走正式登记，仅显式 DFGYL_DEV_SKIP_REGISTER=1 才离线跳过。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DFGYL="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$DFGYL/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${DFGYL_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$DFGYL" --game-id dfgyl --package com.gg.touhoulw --version 1.0.0 \
  --menu-apk "$DFGYL/build/payload/menu.apk" \
  --hook-so "$DFGYL/build/payload/libdfgyl_hook.so" \
  --hook-name libdfgyl_hook.so \
  --guard-so "$DFGYL/build/payload/libstarryguard.so" \
  --cargo-out "$DFGYL/build/payload/cargo.bin" \
  --pin-out "$DFGYL/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$DFGYL/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$DFGYL/build/payload/$f") B"
done
