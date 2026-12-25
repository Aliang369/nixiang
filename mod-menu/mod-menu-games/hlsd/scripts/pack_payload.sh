#!/usr/bin/env bash
# 打包火力苏打私有 XGYX 载荷；默认走正式登记，仅显式 HLSD_DEV_SKIP_REGISTER=1 才离线跳过。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
HLSD="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$HLSD/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${HLSD_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$HLSD" --game-id hlsd --package com.xd.t3game --version 1.0.0 \
  --menu-apk "$HLSD/build/payload/menu.apk" \
  --hook-so "$HLSD/build/payload/libhlsd_hook.so" \
  --hook-name libhlsd_hook.so \
  --guard-so "$HLSD/build/payload/libstarryguard.so" \
  --cargo-out "$HLSD/build/payload/cargo.bin" \
  --pin-out "$HLSD/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$HLSD/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$HLSD/build/payload/$f") B"
done
