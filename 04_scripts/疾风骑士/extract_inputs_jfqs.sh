#!/usr/bin/env bash
# 疾风骑士 70.0.4：只读提取分析输入到临时目录（收尾清理）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
BASE="$NIXIANG_ROOT/02_apks/疾风骑士/疾风骑士_70.0.4_official.apk"
OUT="$NIXIANG_ROOT/13_scratch/jfqs_analysis"
[ -s "$BASE" ] || { echo "ERROR: missing base $BASE" >&2; exit 1; }
mkdir -p "$OUT"
for f in lib/arm64-v8a/libil2cpp.so assets/bin/Data/Managed/Metadata/global-metadata.dat AndroidManifest.xml; do
  mkdir -p "$OUT/$(dirname "$f")"
  unzip -p "$BASE" "$f" > "$OUT/$f"
done
md5sum "$OUT/lib/arm64-v8a/libil2cpp.so" "$OUT/assets/bin/Data/Managed/Metadata/global-metadata.dat"
sha256sum "$OUT/lib/arm64-v8a/libil2cpp.so" "$OUT/assets/bin/Data/Managed/Metadata/global-metadata.dat"
"$NIXIANG_PYTHON" - "$OUT/assets/bin/Data/Managed/Metadata/global-metadata.dat" <<'PY'
import struct,sys
b=open(sys.argv[1],'rb').read(16)
print('metadata sanity=%08x version=%d' % struct.unpack('<II', b[:8]))
PY
echo "DONE: $OUT"
