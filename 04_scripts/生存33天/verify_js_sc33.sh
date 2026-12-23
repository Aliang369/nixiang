#!/usr/bin/env bash
# 生存33天：解密热更/内置脚本，跑离线补丁预览与 node 语法检查。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
OUT="$NIXIANG/13_scratch/sc33_analysis"
"$NIXIANG_PYTHON" "$SCRIPT_DIR/fingerprint_sc33.py" \
  --hot-jsc "$NIXIANG/13_scratch/sc33_hotupdate/index.jsc" \
  --builtin-jsc "$OUT/assets_assets_main_index.jsc" --out-dir "$OUT"
"$NIXIANG_PYTHON" "$SCRIPT_DIR/sc33_offline_verify.py" "$OUT/hot_plain.js" "$OUT/preview_v222.js"
node --check "$OUT/preview_v222.js"
echo "[verify-js] syntax ok"
