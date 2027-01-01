#!/usr/bin/env bash
# 霓虹深渊2：从本轮官方底包重建 TapTap 签名处理 killer dex（classes6.dex）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NHSY2DZ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$NHSY2DZ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
source "$NHSY2DZ/scripts/nhsy2dz_meta.sh"
nhsy2dz_sync_version_meta "$NIXIANG/04_scripts/霓虹深渊2/official_apk.json"
BASE="$NHSY2DZ_BASE"
EXPECT_MD5="$NHSY2DZ_BASE_MD5"
OFFICIAL_MD5="$NHSY2DZ_CERT_MD5"
KILLER_SRC="$NIXIANG/04_scripts/霓虹深渊2/assets/nhsy2_killer_smali"
SMALI="$NIXIANG/01_tools/smali/smali"
WORK="$NHSY2DZ_SCRATCH/killer"
OUT="$NHSY2DZ/build/killer/classes6.dex"
[ -f "$BASE" ] || { echo "ERROR: missing $BASE" >&2; exit 1; }
[ "$(md5sum "$BASE" | awk '{print $1}')" = "$EXPECT_MD5" ] || { echo "ERROR: base md5 mismatch" >&2; exit 1; }
[ -d "$KILLER_SRC/mt" ] || { echo "ERROR: missing killer smali source" >&2; exit 1; }
rm -rf "$WORK"; mkdir -p "$WORK/smali/bin" "$NHSY2DZ/build/killer"
python3 - "$BASE" "$WORK/ANDROID-.RSA" <<'PY'
import sys, zipfile
z=zipfile.ZipFile(sys.argv[1])
cand=[n for n in z.namelist() if n.startswith("META-INF/") and n.upper().endswith(".RSA")]
assert len(cand)==1, cand
open(sys.argv[2],"wb").write(z.read(cand[0]))
print("rsa",cand[0],len(z.read(cand[0])))
PY
openssl pkcs7 -inform DER -in "$WORK/ANDROID-.RSA" -print_certs -out "$WORK/cert.pem" 2>/dev/null
openssl x509 -in "$WORK/cert.pem" -outform DER -out "$WORK/official.der"
FPR="$(openssl x509 -in "$WORK/cert.pem" -noout -fingerprint -md5 | sed 's/.*=//; s/://g' | tr 'A-Z' 'a-z')"
[ "$FPR" = "$OFFICIAL_MD5" ] || { echo "ERROR: official cert md5=$FPR" >&2; exit 1; }
cp -R "$KILLER_SRC/mt/." "$WORK/smali/bin/mt/"
python3 - "$WORK/smali" "$WORK/official.der" "com.veewo.neonabyss2" <<'PY'
import base64, io, os, sys
root, der_path, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
der = open(der_path, "rb").read()
b64 = base64.b64encode(der).decode()
wrapped = "\\n".join(b64[i:i+76] for i in range(0, len(b64), 76))
p = os.path.join(root, "bin/mt/signature/KillerApplication193.smali")
t = io.open(p, encoding="utf-8").read()
assert t.count(".super Landroid/app/Application;") == 1
PKG_PH = 'const-string v1, "@@PKG@@"'
PKG_LEGACY = 'const-string v1, "com.wanda.sf3.wd"'
HITS = t.count(PKG_PH) + t.count(PKG_LEGACY)
assert HITS == 1, "package anchor hits=%d" % HITS
t = t.replace(PKG_PH, 'const-string v1, "%s"' % pkg, 1)
t = t.replace(PKG_LEGACY, 'const-string v1, "%s"' % pkg, 1)
CERT_PH = 'const-string v0, "@@CERT_B64_WRAPPED@@"'
assert t.count(CERT_PH) == 1
t = t.replace(CERT_PH, 'const-string v0, "%s"' % wrapped, 1)
assert "@@" not in t
io.open(p, "w", encoding="utf-8", newline="\n").write(t)
print("killer patched package=%s der=%d" % (pkg, len(der)))
PY
"$SMALI" assemble -o "$OUT" "$WORK/smali"
[ -s "$OUT" ] || { echo "ERROR: killer dex missing" >&2; exit 1; }
echo "[killer] $OUT $(wc -c < "$OUT") B"
