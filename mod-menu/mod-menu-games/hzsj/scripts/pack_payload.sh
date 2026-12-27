#!/usr/bin/env bash
# 打包魂坠深境私有 XGYX 载荷；release 走正式登记。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
HZSJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$HZSJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="$NIXIANG_PYTHON"
EXTRA=()
if [ "${HZSJ_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$HZSJ" --game-id hzsj --package com.chillyroom.containerofsoul.yw --version 1.0.0 \
  --menu-apk "$HZSJ/build/payload/menu.apk" \
  --hook-so "$HZSJ/build/payload/libhzsj_hook.so" \
  --hook-name libhzsj_hook.so \
  --guard-so "$HZSJ/build/payload/libstarryguard.so" \
  --cargo-out "$HZSJ/build/payload/cargo.bin" \
  --pin-out "$HZSJ/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$HZSJ/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$HZSJ/build/payload/$f") B"
done
