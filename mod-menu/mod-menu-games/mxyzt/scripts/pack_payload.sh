#!/usr/bin/env bash
# 打包冒险与征途私有 XGYX 载荷；默认正式登记，仅显式 MXYZT_DEV_SKIP_REGISTER=1 才离线跳过。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MXYZT="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MXYZT/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${MXYZT_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$MXYZT" --game-id mxyzt --package com.mxyzt.gzmy --version 1.0.0 \
  --menu-apk "$MXYZT/build/payload/menu.apk" \
  --hook-so "$MXYZT/build/payload/libmxyzt_hook.so" \
  --hook-name libmxyzt_hook.so \
  --guard-so "$MXYZT/build/payload/libstarryguard.so" \
  --cargo-out "$MXYZT/build/payload/cargo.bin" \
  --pin-out "$MXYZT/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$MXYZT/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$MXYZT/build/payload/$f") B"
done