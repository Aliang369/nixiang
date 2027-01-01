#!/usr/bin/env bash
# 爆裂防线 blfx TapTap 改包法 classes.dex 静态补丁
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BLFX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BLFX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python3}"
BASE="${BLFX_BASE_APK:-$NIXIANG/02_apks/爆裂防线.apk}"
[ -f "$BASE" ] || { echo "ERROR: missing base apk $BASE" >&2; exit 1; }
mkdir -p "$BLFX/build/patched"
"$PY" "$(cygpath -m "$NIXIANG/04_scripts/爆裂防线/blfx_patch_tapsdk_dex.py")" \
  --apk "$(cygpath -m "$BASE")" \
  --out "$(cygpath -m "$BLFX/build/patched/classes.dex")" \
  --work "$(cygpath -m "$NIXIANG/13_scratch/blfx/tapdex_work")"
echo "[prepare_dex] done"
