#!/usr/bin/env bash
# yqqs 私有打包：Guard v2 finalize/register 生成 pin，再把 pin 与载荷一起装进 XGYX 签名块 cargo（APK 内不放 assets pin）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YQQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YQQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
PAYLOAD="$YQQS/build/payload"
STATE="$YQQS/build/guard/state.json"
PIN="$PAYLOAD/starry_guard_pin.json"
CARGO="$PAYLOAD/cargo.bin"
REG="$YQQS/build/guard/register_guard_build.json"
[ -f "$STATE" ] || { echo "ERROR: missing $STATE (run build_payload first)" >&2; exit 1; }
for f in "$PAYLOAD/menu.apk" "$PAYLOAD/libyqqs_hook.so" "$PAYLOAD/libstarryguard.so"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" finalize \
  --state "$STATE" \
  --menu-apk "$PAYLOAD/menu.apk" \
  --hook-so "$PAYLOAD/libyqqs_hook.so" \
  --guard-so "$PAYLOAD/libstarryguard.so" \
  --hook-name libyqqs_hook.so \
  --package com.ChillyRoom.DungeonShooter \
  --game-id yqqs \
  --pin-out "$PIN" \
  --register-out "$REG"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" pack \
  --menu-apk "$PAYLOAD/menu.apk" \
  --hook-so "$PAYLOAD/libyqqs_hook.so" \
  --pin "$PIN" \
  --out "$CARGO" \
  --game-id yqqs
echo "[pack_payload] done cargo=$CARGO pin=$PIN"
