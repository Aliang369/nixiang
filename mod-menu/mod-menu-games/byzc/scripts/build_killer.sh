#!/usr/bin/env bash
# 白银之城 1.0.0.0 — rebuild parameterized ApkSignatureKillerEx dex with official cert DER.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BYZC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BYZC/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
BASE_APK="${BYZC_BASE_APK:-$NIXIANG/02_apks/白银之城/白银之城_1.0.0.0_vc52_官方原版.apk}"
PKG="com.happyelements.silverpalace"
CERT_SHA256_EXPECT="778f3c4131b11905d802bb96f2380fea93b8a23354a27f251c2f63e9941b5ba4"
SMALI_SRC="$BYZC/killer_smali"
SMALI_JAR="$NIXIANG/01_tools/smali/smali-fat.jar"
JAVA="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA" ] || JAVA="$NIXIANG_JAVA17/bin/java"
OUTDIR="${BYZC_KILLER_OUTDIR:-$BYZC/build/killer}"
OUT="$OUTDIR/byzc_signature_killer.dex"
PY="${NIXIANG_PYTHON:-python}"
[ -f "$BASE_APK" ] || { echo "ERROR: missing base apk $BASE_APK" >&2; exit 1; }
[ -f "$SMALI_JAR" ] || { echo "ERROR: missing $SMALI_JAR" >&2; exit 1; }
mkdir -p "$OUTDIR/logs"
echo "[1/3] extract official cert DER from APK Sig Block v2"
"$PY" - "$BASE_APK" "$OUTDIR/logs/cert.b64" "$CERT_SHA256_EXPECT" "$OUTDIR/logs/cert.wrapped" <<'PY'
import base64, hashlib, struct, sys
from pathlib import Path
apk, out_raw, want, out_wrapped = sys.argv[1:5]
data = open(apk, 'rb').read()
i = data.rfind(b'APK Sig Block 42')
if i < 0: raise SystemExit('no APK Sig Block 42')
size = struct.unpack('<Q', data[i-8:i])[0]
block = data[i+16-size-8:i+16]
pos, end, pairs = 8, len(block) - 24, {}
while pos < end:
    plen = struct.unpack('<Q', block[pos:pos+8])[0]
    pid = struct.unpack('<I', block[pos+8:pos+12])[0]
    pairs[pid] = block[pos+12:pos+8+plen]
    pos += 8 + plen
def lp(b):
    n = struct.unpack('<I', b[:4])[0]
    return b[4:4+n], b[4+n:]
v2 = pairs.get(0x7109871a) or pairs.get(0xf05368c0)
signers, _ = lp(v2); signer, _ = lp(signers); signed, _ = lp(signer)
_, rest = lp(signed); certs, _ = lp(rest); der, _ = lp(certs)
sha = hashlib.sha256(der).hexdigest()
if sha != want: raise SystemExit('cert sha mismatch: %s' % sha)
b64 = base64.b64encode(der).decode()
Path(out_raw).write_text(b64, encoding='utf-8')
Path(out_wrapped).write_text((chr(92) + 'n').join(b64[j:j+64] for j in range(0, len(b64), 64)) + (chr(92) + 'n'), encoding='utf-8')
print('cert DER %d B sha256 %s' % (len(der), sha))
PY
echo "[2/3] bake package/cert into smali"
rm -rf "$OUTDIR/work"
mkdir -p "$OUTDIR/work/smali/bin"
cp -R "$SMALI_SRC/." "$OUTDIR/work/smali/bin/"
"$PY" - "$OUTDIR/work/smali/bin/mt/signature/KillerApplication193.smali" "$OUTDIR/logs/cert.wrapped" "$PKG" <<'PY'
import sys
from pathlib import Path
p=Path(sys.argv[1]); cert=Path(sys.argv[2]).read_text(encoding='utf-8'); pkg=sys.argv[3]
t=p.read_text(encoding='utf-8')
if '@@CERT_B64_WRAPPED@@' not in t or '"@@PKG@@"' not in t: raise SystemExit('smali placeholders missing')
p.write_text(t.replace('@@CERT_B64_WRAPPED@@', cert).replace('"@@PKG@@"', '"'+pkg+'"'), encoding='utf-8')
PY
echo "[3/3] assemble killer dex"
"$JAVA" -jar "$SMALI_JAR" assemble -o "$OUT" "$OUTDIR/work/smali"
echo "killer=$OUT size=$(wc -c < "$OUT" | tr -d ' ')"
sha256sum "$OUT" | awk '{print "sha256=" $1}'
