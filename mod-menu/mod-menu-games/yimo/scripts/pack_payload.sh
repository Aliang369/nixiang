#!/usr/bin/env bash
# 打包伊莫私有 XGYX 载荷；release 走正式登记，diag 仅本地签名调试（dev-skip-register）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YIMO="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YIMO/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
VARIANT="$(cat "$YIMO/build/payload/variant.txt" 2>/dev/null || echo release)"
EXTRA=()
# 诊断包也必须走真实登记，否则服务端返回 core_unknown 会把菜单全部置为禁止使用。
# 只有显式设置 YIMO_DEV_SKIP_REGISTER=1 才生成不登记的离线开发包。
if [ "${YIMO_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$YIMO" --game-id ym --package com.x.yimoo.official --version 1.0.0 \
  --menu-apk "$YIMO/build/payload/menu.apk" \
  --hook-so "$YIMO/build/payload/libyimo_hook.so" \
  --hook-name libyimo_hook.so \
  --guard-so "$YIMO/build/payload/libstarryguard.so" \
  --cargo-out "$YIMO/build/payload/cargo.bin" \
  --pin-out "$YIMO/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$YIMO/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$YIMO/build/payload/$f") B"
done
