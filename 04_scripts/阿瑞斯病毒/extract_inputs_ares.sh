#!/usr/bin/env bash
# 阿瑞斯病毒：只读提取斌哥包到临时分析目录，保留原始 APK 不动。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
PY_BIN="${NIXIANG_PYTHON:-python3}"
APK="$NIXIANG_ROOT/02_apks/阿瑞斯病毒/阿瑞斯病毒_2.0.0_斌哥改包.apk"
OUT="$NIXIANG_ROOT/13_scratch/ares_analysis/apk"
[ -f "$APK" ] || { echo "ERROR: APK missing: $APK" >&2; exit 1; }

"$PY_BIN" - "$APK" "$OUT" <<'PY'
import os, shutil, sys, zipfile
apk, out = sys.argv[1:]
if os.path.isdir(out):
    shutil.rmtree(out)
os.makedirs(out, exist_ok=True)
with zipfile.ZipFile(apk) as z:
    z.extractall(out)
    print('extracted_files=%d' % len(z.namelist()))
PY

echo "extracted=$OUT"
