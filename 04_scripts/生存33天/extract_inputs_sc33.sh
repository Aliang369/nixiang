#!/usr/bin/env bash
# 生存33天：从已拉取原版只读提取分析输入到临时目录（不作为交付物）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
REL="$(tr -d '\r\n' < "$SCRIPT_DIR/.base_apk_path")"
BASE="$NIXIANG/$REL"
OUT="$NIXIANG/13_scratch/sc33_analysis"
mkdir -p "$OUT"
python - "$BASE" "$OUT" <<'PY'
import sys, zipfile, os, hashlib
base, out = sys.argv[1], sys.argv[2]
need = ["lib/arm64-v8a/libcocos2djs.so", "AndroidManifest.xml", "assets/assets/main/index.jsc", "assets/diff/mainRes.json"]
with zipfile.ZipFile(base) as z:
    names = z.namelist()
    with open(os.path.join(out, "zip_entries.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(names))
    for name in need:
        try:
            data = z.read(name)
        except KeyError:
            print("MISSING", name)
            continue
        dst = os.path.join(out, name.replace("/", "_"))
        open(dst, "wb").write(data)
        print(len(data), hashlib.sha256(data).hexdigest(), name, "->", dst)
    for name in names:
        if name.endswith(".dex") and "/" not in name:
            data = z.read(name)
            dst = os.path.join(out, name)
            open(dst, "wb").write(data)
            print(len(data), hashlib.sha256(data).hexdigest(), name, "->", dst)
PY
