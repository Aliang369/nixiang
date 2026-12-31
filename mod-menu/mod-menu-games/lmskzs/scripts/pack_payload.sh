#!/usr/bin/env bash
# 打包绿梦私有 XGYX 载荷；release 走正式登记（auto register），diag 也按既有口径登记。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LMSKZS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$LMSKZS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${LMSKZS_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$LMSKZS" --game-id lmskzs --package com.zhuziplay.lvmengnew.op --version 1.0.0 \
  --menu-apk "$LMSKZS/build/payload/menu.apk" \
  --hook-so "$LMSKZS/build/payload/liblmskzs_hook.so" \
  --hook-name liblmskzs_hook.so \
  --guard-so "$LMSKZS/build/payload/libstarryguard.so" \
  --cargo-out "$LMSKZS/build/payload/cargo.bin" \
  --pin-out "$LMSKZS/build/payload/starry_guard_pin.json" \
  ${EXTRA[@]+"${EXTRA[@]}"}
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$LMSKZS/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$LMSKZS/build/payload/$f") B"
done
