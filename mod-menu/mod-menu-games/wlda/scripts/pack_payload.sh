#!/usr/bin/env bash
# 打包蔚蓝档案私有 XGYX 载荷：公共 guard_build.py finalize（schema 2 签发 + 自动登记）+ xgyx_tool pack（XOR 0xA5）。
# 正式构建禁止 --dev-skip-register：登记失败直接失败退出。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export PYTHONUTF8=1
PY="${NIXIANG_PYTHON:-python}"

"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" finalize \
  --state "$GAME_DIR/build/guard/state.json" \
  --menu-apk "$GAME_DIR/build/payload/menu.apk" \
  --hook-so "$GAME_DIR/build/payload/libwlda_hook-arm64-v8a.so" \
  --hook-name "libwlda_hook-arm64-v8a.so" \
  --guard-so "$GAME_DIR/build/payload/libstarryguard-arm64-v8a.so" \
  --pin-out "$GAME_DIR/build/payload/starry_guard_pin.json" \
  --game-id "wlda" --package "com.RoamingStar.BlueArchive" --version 1.0.0

"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" pack \
  --menu-apk "$GAME_DIR/build/payload/menu.apk" \
  --hook-so "$GAME_DIR/build/payload/libwlda_hook-arm64-v8a.so" \
  --pin "$GAME_DIR/build/payload/starry_guard_pin.json" \
  --framework-dex "$GAME_DIR/build/bootstrap/framework.dex" \
  --out "$GAME_DIR/build/payload/cargo.bin" \
  --game-id "wlda" --xor 0xA5

for f in cargo.bin starry_guard_pin.json; do
  [ -s "$GAME_DIR/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$GAME_DIR/build/payload/$f") B"
done
