#!/usr/bin/env bash
# 流放地牢：从已拉取原版只读提取分析输入到临时目录（不作为交付物）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
REL="$(tr -d '\r\n' < "$SCRIPT_DIR/.base_apk_path")"
BASE="$NIXIANG/$REL"
OUT="$NIXIANG/13_scratch/lfdl_analysis"
mkdir -p "$OUT"
python - "$BASE" "$OUT" <<'PY'
import sys, zipfile, os, hashlib
base, out = sys.argv[1], sys.argv[2]
need = ["lib/arm64-v8a/libcocos.so", "classes2.dex", "classes3.dex", "assets/assets/main/index.js"]
with zipfile.ZipFile(base) as z:
    for name in need:
        data = z.read(name)
        dst = os.path.join(out, name.replace("/", "_"))
        open(dst, "wb").write(data)
        print(len(data), hashlib.sha256(data).hexdigest(), name, "->", dst)
PY
