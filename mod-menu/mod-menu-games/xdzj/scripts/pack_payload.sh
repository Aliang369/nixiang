#!/usr/bin/env bash
# 现代战舰 — xdzj XGYX 载荷 + schema 2 CoreManifest 签发 + 自动后台登记 + pin 生成
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
XDZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$XDZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
EXTRA=()
if [ "${XDZJ_DEV_SKIP_REGISTER:-0}" = "1" ]; then EXTRA+=(--dev-skip-register); fi
"$PY" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$XDZJ" --game-id xdzj --package com.Shooter.ModernWarships --version 1.0.0 \
  --menu-apk "$XDZJ/build/payload/menu.apk" \
  --hook-so "$XDZJ/build/payload/libxdzj_hook.so" \
  --hook-name libxdzj_hook.so \
  --guard-so "$XDZJ/build/payload/libstarryguard.so" \
  --cargo-out "$XDZJ/build/payload/cargo.bin" \
  --pin-out "$XDZJ/build/payload/starry_guard_pin.json" \
  "${EXTRA[@]}"
for f in cargo.bin starry_guard_pin.json; do
  [ -s "$XDZJ/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[pack] $f $(wc -c < "$XDZJ/build/payload/$f") B"
done

# 同步本次 Guard v2 参数到本游戏 pipeline.json params（状态活文件，不参与输入陈旧度哈希）
"$PY" - "$XDZJ/build/guard/state.json" "$NIXIANG/04_scripts/现代战舰/pipeline.json" <<'PY'
import json, sys
st = json.load(open(sys.argv[1], encoding="utf-8"))
p_path = sys.argv[2]
p = json.load(open(p_path, encoding="utf-8"))
pr = p.setdefault("params", {})
pr["guard_core_build_id"] = st["core_build_id"]
pr["guard_watermark"] = st["watermark"]
pr["guard_params_variant"] = st["params_variant"]
pr["guard_layer_order"] = st["layer_order"]
with open(p_path, "w", encoding="utf-8", newline="\n") as f:
    json.dump(p, f, ensure_ascii=False, indent=2)
    f.write("\n")
PY
