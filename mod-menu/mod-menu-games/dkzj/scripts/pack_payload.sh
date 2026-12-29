#!/usr/bin/env bash
# 打包蛋壳战机私有 XGYX 载荷；默认走正式登记。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DKZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$DKZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="$NIXIANG_PYTHON"
EXTRA=()
if [ "${DKZJ_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$DKZJ" --game-id dkzj --package com.survivor.acecn --version 1.0.0 \
  --menu-apk "$DKZJ/build/payload/menu.apk" \
  --hook-so "$DKZJ/build/payload/libdkzj_hook.so" \
  --hook-name libdkzj_hook.so \
  --guard-so "$DKZJ/build/payload/libstarryguard.so" \
  --cargo-out "$DKZJ/build/payload/cargo.bin" \
  --pin-out "$DKZJ/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$DKZJ/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$DKZJ/build/payload/$f") B"
done
