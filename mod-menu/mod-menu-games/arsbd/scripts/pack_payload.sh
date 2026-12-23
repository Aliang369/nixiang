#!/usr/bin/env bash
# 打包阿瑞斯病毒私有 XGYX 载荷；默认走正式登记，仅显式 ARSBD_DEV_SKIP_REGISTER=1 才离线跳过。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ARSBD="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$ARSBD/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${ARSBD_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$ARSBD" --game-id arsbd --package com.zzonegame.aresvirus --version 1.0.0 \
  --menu-apk "$ARSBD/build/payload/menu.apk" \
  --hook-so "$ARSBD/build/payload/libarsbd_hook.so" \
  --hook-name libarsbd_hook.so \
  --guard-so "$ARSBD/build/payload/libstarryguard.so" \
  --cargo-out "$ARSBD/build/payload/cargo.bin" \
  --pin-out "$ARSBD/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$ARSBD/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$ARSBD/build/payload/$f") B"
done
