#!/usr/bin/env bash
# 打包蛮荒大陆私有 XGYX 载荷；默认正式登记，仅显式 MHDL_DJ_DEV_SKIP_REGISTER=1 才离线跳过。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MHDL_DJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MHDL_DJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${MHDL_DJ_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$MHDL_DJ" --game-id mhdldj --package com.hegu.dnf.test --version 1.0.0 \
  --menu-apk "$MHDL_DJ/build/payload/menu.apk" \
  --hook-so "$MHDL_DJ/build/payload/libmhdldj_hook.so" \
  --hook-name libmhdldj_hook.so \
  --guard-so "$MHDL_DJ/build/payload/libstarryguard.so" \
  --cargo-out "$MHDL_DJ/build/payload/cargo.bin" \
  --pin-out "$MHDL_DJ/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$MHDL_DJ/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$MHDL_DJ/build/payload/$f") B"
done