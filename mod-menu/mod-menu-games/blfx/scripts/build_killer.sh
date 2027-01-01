#!/usr/bin/env bash
# 爆裂防线 blfx killer dex：复用 A5 文本 smali 模板烘焙（官方 DER + 包名，二进制不落盘入库）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BLFX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BLFX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python3}"
BASE="${BLFX_BASE_APK:-$NIXIANG/02_apks/爆裂防线.apk}"
[ -f "$BASE" ] || { echo "ERROR: missing base apk $BASE" >&2; exit 1; }
mkdir -p "$BLFX/build/killer"
"$PY" "$(cygpath -m "$NIXIANG/04_scripts/爆裂防线/blfx_build_killer_dex.py")" \
  --apk "$(cygpath -m "$BASE")" --pkg com.muyegame.blfx \
  --template "$(cygpath -m "$NIXIANG/04_scripts/爆裂防线/assets/blfx_killer_smali")" \
  --out "$(cygpath -m "$BLFX/build/killer/killer.dex")"
K="$BLFX/build/killer/killer.dex"
[ -s "$K" ] || { echo "ERROR: killer dex missing" >&2; exit 1; }
echo "[build_killer] done $(wc -c < "$K" | tr -d ' ') B"
