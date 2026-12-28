#!/usr/bin/env bash
# 打包境界刀鸣九游私有 XGYX 载荷；release 走正式登记，dev 仅本地签名调试（dev-skip-register）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
set -- --game-dir "$GAME_DIR" --game-id "jjdm-jy" --package "com.hermes.blade.aligames" --version 1.0.0 \
  --menu-apk "$GAME_DIR/build/payload/menu.apk" \
  --hook-so "$GAME_DIR/build/payload/libjjdm_hook.so" \
  --hook-name libjjdm_hook.so \
  --guard-so "$GAME_DIR/build/payload/libstarryguard.so" \
  --cargo-out "$GAME_DIR/build/payload/cargo.bin" \
  --pin-out "$GAME_DIR/build/payload/starry_guard_pin.json"
if [ "${JJDM_DEV_SKIP_REGISTER:-0}" = "1" ]; then set -- "$@" --dev-skip-register; fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" "$@"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$GAME_DIR/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$GAME_DIR/build/payload/$f") B"
done
