#!/usr/bin/env bash
# 打包消消英雄2私有 XGYX 载荷；默认走正式登记，仅显式 XXYX2_DEV_SKIP_REGISTER=1 才离线跳过。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
XXYX2="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$XXYX2/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${XXYX2_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$XXYX2" --game-id xxyx2 --package com.blina.match2.tt --version 1.0.0 \
  --menu-apk "$XXYX2/build/payload/menu.apk" \
  --hook-so "$XXYX2/build/payload/libxxyx2_hook.so" \
  --hook-name libxxyx2_hook.so \
  --guard-so "$XXYX2/build/payload/libstarryguard.so" \
  --cargo-out "$XXYX2/build/payload/cargo.bin" \
  --pin-out "$XXYX2/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$XXYX2/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$XXYX2/build/payload/$f") B"
done
