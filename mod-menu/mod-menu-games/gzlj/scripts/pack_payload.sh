#!/usr/bin/env bash
# 打包公主连结私有 XGYX 载荷（双架构 hook/guard + framework.dex + pin）；release 走正式登记。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
"$PY" "$GAME_DIR/scripts/pack_payload_gzlj.py" \
  --game-dir "$GAME_DIR" --game-id "gzlj" --package "com.bilibili.priconne" --version 1.0.0 \
  --menu-apk "$GAME_DIR/build/payload/menu.apk" \
  --hook-so-arm64 "$GAME_DIR/build/payload/libgzlj_hook-arm64-v8a.so" \
  --hook-so-x86 "$GAME_DIR/build/payload/libgzlj_hook-x86_64.so" \
  --guard-so-arm64 "$GAME_DIR/build/payload/libstarryguard-arm64-v8a.so" \
  --guard-so-x86 "$GAME_DIR/build/payload/libstarryguard-x86_64.so" \
  --framework-dex "$GAME_DIR/build/bootstrap/framework.dex" \
  --cargo-out "$GAME_DIR/build/payload/cargo.bin" \
  --pin-out "$GAME_DIR/build/payload/starry_guard_pin.json" \
  ${GZLJ_DEV_SKIP_REGISTER:+--dev-skip-register}
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$GAME_DIR/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$GAME_DIR/build/payload/$f") B"
done
