#!/usr/bin/env bash
# 境界刀鸣 — 用官方底包证书烘焙 MT ApkSignatureKillerEx 形态的 killer dex。
# 只改两个占位符：包名 + 官方证书 DER；模板固定来自 不一样西游/assets/byyxy_killer_smali。
set -euo pipefail

ROOT="${NIXIANG_ROOT:-$(cd "$(dirname "$0")/../../.." && pwd)}"
BASE="${1:-$ROOT/02_apks/境界刀鸣/境界刀鸣_1.43.225036_taptap_official_from_device.apk}"
OUTDIR="${2:-$ROOT/13_scratch/jjdm_143_build/killer_dex}"
PKG="com.blade.bd"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/jjdm_killer.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

TEMPLATE="$ROOT/04_scripts/不一样西游/assets/byyxy_killer_smali"
SMALI="$ROOT/01_tools/smali/smali"
BAKSMALI="$ROOT/01_tools/smali/baksmali"
CERT="$WORK/official_cert.der"

[[ -f "$BASE" ]] || { echo "ERROR: missing base apk $BASE"; exit 1; }
[[ -d "$TEMPLATE" ]] || { echo "ERROR: missing killer smali template $TEMPLATE"; exit 1; }
[[ -x "$SMALI" ]] || { echo "ERROR: missing smali $SMALI"; exit 1; }
[[ -x "$BAKSMALI" ]] || { echo "ERROR: missing baksmali $BAKSMALI"; exit 1; }

mkdir -p "$WORK/root/bin" "$OUTDIR"
cp -R "$TEMPLATE/." "$WORK/root/bin/"

python - "$BASE" "$CERT" <<'PY'
import hashlib
import struct
import sys

def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]

def u64(b, o):
    return struct.unpack_from("<Q", b, o)[0]

def lp(b, o):
    n = u32(b, o)
    return b[o + 4:o + 4 + n], o + 4 + n

data = open(sys.argv[1], "rb").read()
magic = b"APK Sig Block 42"
mp = data.rfind(magic)
if mp < 0:
    raise SystemExit("no APK Signing Block")
pid = data.rfind(struct.pack("<I", 0x7109871A), mp - 200000, mp)
if pid < 0:
    raise SystemExit("v2 block not found")
pair_len = u64(data, pid - 8)
val = data[pid + 4:pid - 8 + 8 + pair_len]
signers, _ = lp(val, 0)
signer, _ = lp(signers, 0)
signed_data, _ = lp(signer, 0)
_digests, o = lp(signed_data, 0)
certs, _ = lp(signed_data, o)
cert, _ = lp(certs, 0)
open(sys.argv[2], "wb").write(cert)
print("cert bytes", len(cert), "md5", hashlib.md5(cert).hexdigest())
PY

python - "$WORK/root/bin/mt/signature/KillerApplication193.smali" "$CERT" "$PKG" <<'PY'
import base64
import sys
from pathlib import Path

path, cert_path, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
p = Path(path)
text = p.read_text(encoding="utf-8")
b64 = base64.b64encode(Path(cert_path).read_bytes()).decode()
wrapped = "\\n".join(b64[i:i + 64] for i in range(0, len(b64), 64)) + "\\n"
if "@@CERT_B64_WRAPPED@@" not in text or '"@@PKG@@"' not in text:
    raise SystemExit("placeholder missing")
text = text.replace("@@CERT_B64_WRAPPED@@", wrapped).replace('"@@PKG@@"', '"%s"' % pkg)
p.write_text(text, encoding="utf-8")
PY

"$SMALI" assemble -o "$OUTDIR/classes.dex" "$WORK/root"
"$BAKSMALI" d -o "$WORK/verify" "$OUTDIR/classes.dex" >/dev/null
grep -q '^\.super Landroid/app/Application;' "$WORK/verify/bin/mt/signature/KillerApplication193.smali"
grep -q "const-string v1, \"$PKG\"" "$WORK/verify/bin/mt/signature/KillerApplication193.smali"
! grep -q '@@' "$WORK/verify/bin/mt/signature/KillerApplication193.smali"

ls -l "$OUTDIR/classes.dex"
md5sum "$OUTDIR/classes.dex"
