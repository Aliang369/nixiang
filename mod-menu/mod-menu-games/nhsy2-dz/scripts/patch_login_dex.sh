#!/usr/bin/env bash
# 霓虹深渊2：classes3.dex 仅替换 TapTap ClientLoginUtils.isClientLogin 方法体（恒 false）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NHSY2DZ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$NHSY2DZ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
source "$NHSY2DZ/scripts/nhsy2dz_meta.sh"
nhsy2dz_sync_version_meta "$NIXIANG/04_scripts/霓虹深渊2/official_apk.json"
BASE="$NHSY2DZ_BASE"
EXPECT_MD5="$NHSY2DZ_BASE_MD5"
BAKSMALI="$NIXIANG/01_tools/smali/baksmali"
SMALI="$NIXIANG/01_tools/smali/smali"
WORK="$NHSY2DZ_SCRATCH/login"
OUT="$NHSY2DZ/build/patched/classes3.dex"
[ "$(md5sum "$BASE" | awk '{print $1}')" = "$EXPECT_MD5" ] || { echo "ERROR: base md5 mismatch" >&2; exit 1; }
rm -rf "$WORK"; mkdir -p "$WORK" "$NHSY2DZ/build/patched"
python3 - "$BASE" "$WORK/classes3.dex" <<'PY'
import sys,zipfile
open(sys.argv[2],"wb").write(zipfile.ZipFile(sys.argv[1]).read("classes3.dex"))
PY
"$BAKSMALI" d "$WORK/classes3.dex" -o "$WORK/smali" >/dev/null
python3 - "$WORK/smali" <<'PY'
import re, sys
from pathlib import Path
root = Path(sys.argv[1])
def all_method_headers():
    hdr = {}
    for f in root.rglob("*.smali"):
        hs = [l.strip() for l in f.read_text(encoding="utf-8").splitlines() if l.startswith(".method ")]
        if hs: hdr[str(f.relative_to(root))] = hs
    return hdr
BEFORE = all_method_headers()
p = root / "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali"
t = p.read_text(encoding="utf-8")
sig = "isClientLogin(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Z"
m = re.search(r"(?ms)^\.method [^\n]*" + re.escape(sig) + r"\n.*?^\.end method\n", t)
if not m: raise SystemExit("ERROR: isClientLogin method missing")
body = ".method public final " + sig + "\n    .registers 3\n\n    const/4 p0, 0x0\n\n    return p0\n.end method\n"
p.write_text(t[:m.start()] + body + t[m.end():], encoding="utf-8")
AFTER = all_method_headers()
assert set(AFTER) == set(BEFORE), "smali file set changed"
for rel, hs in BEFORE.items():
    if AFTER[rel] != hs: raise SystemExit("ERROR: method headers changed in " + rel)
print("patched isClientLogin; method headers unchanged: %d" % sum(len(v) for v in BEFORE.values()))
PY
if grep -rq "starry_sign_bypass" "$WORK/smali"; then echo "ERROR: old sign bypass marker present" >&2; exit 1; fi
"$SMALI" assemble -o "$OUT" "$WORK/smali"
python3 - "$WORK/classes3.dex" "$OUT" <<'PY'
import struct, sys
def hdr(p):
    b=open(p,"rb").read(0x70)
    return [struct.unpack_from("<I",b,o)[0] for o in (0x38,0x40,0x48,0x50,0x58)]
a,b=hdr(sys.argv[1]),hdr(sys.argv[2])
print("classes3 header before=",a,"after=",b)
assert b[4] < 65536 and b[4] <= a[4] and a[4]-b[4] <= 16
PY
echo "[login] $OUT $(wc -c < "$OUT") B"
