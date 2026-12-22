#!/usr/bin/env bash
# 跑跑卡丁车 1.48.2 定制2（ppkdc2）— 新 mod-menu / Guard v2 / ACE 零增条目布局组装
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PPKDC2="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$PPKDC2/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="跑跑卡丁车"
VERSION="1.48.2"
PKG="com.tencent.tmgp.WePop"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_vc1608_原版.apk"
EXPECT_BASE_MD5="a8b2ee935ec4bae0509684be765573b4"
OUT="$NIXIANG/08_output/$GAME"
FINAL="$OUT/${GAME}_${VERSION}_ppkdc2-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/ppkdc2_stage"
CARGO="$PPKDC2/build/payload/cargo.bin"
BOOT_SMALI="$PPKDC2/build/bootstrap/smali"
[ -f "$BASE" ] || { echo "ERROR: missing $BASE" >&2; exit 1; }
for f in "$CARGO" "$BOOT_SMALI/com/starry/magic/ppkdc2/Ppkdc2PayloadLoader.smali" "$PPKDC2/build/payload/menu.apk" "$PPKDC2/build/payload/libppkdc2_hook.so" "$PPKDC2/build/payload/libstarryguard.so"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -f "$FINAL" "$FINAL.idsig" "$WORK/signed.apk" "$WORK/signed.apk.idsig" "$WORK/overlay.apk"

echo "[1/7] dex prepare: bootstrap smali -> classes3; WePopActivity.onCreate -> Ppkdc2PayloadLoader.start"
"$NIXIANG_PYTHON" "$NIXIANG/04_scripts/$GAME/ppkdc2_dex_prepare.py" --base "$BASE" --work "$WORK/sig" --bootstrap-smali "$BOOT_SMALI"

echo "[2/7] equal-length raw-deflate overlay (classes2.dex + classes3.dex)"
"$NIXIANG_PYTHON" "$NIXIANG/04_scripts/$GAME/ppkdc_overlay_dex.py" --base "$BASE" --entry "classes2.dex=$WORK/sig/p2.dex" --entry "classes3.dex=$WORK/sig/p3.dex" --out "$WORK/overlay.apk"

echo "[3/7] sign v1/v2/v3"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v1-signer-name LIGHTSPE --v2-signing-enabled true --v3-signing-enabled true \
  --out "$WORK/signed.apk" "$WORK/overlay.apk"

echo "[4/7] build plaintext verification copy + encrypted PPKD final"
"$NIXIANG_PYTHON" - "$CARGO" "$WORK/cargo_xor.bin" <<'PY'
import sys
b = open(sys.argv[1], "rb").read()
open(sys.argv[2], "wb").write(bytes(x ^ 0xA5 for x in b))
print("PPKD value = XOR(0xA5) of XGYX cargo, bytes=%d" % len(b))
PY
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$WORK/signed.apk" --out "$WORK/plain_verify.apk" --id XGYX --value "$CARGO"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$WORK/signed.apk" --out "$FINAL" --id PPKD --value "$WORK/cargo_xor.bin"

echo "[5/7] verify signature/container/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" | sed -n "1,12p"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$WORK/plain_verify.apk" --id XGYX
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$WORK/plain_verify.apk" --game-dir "$PPKDC2" --game-id ppkdc2 --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" extract "$FINAL" --id PPKD --out "$WORK/ppkd_read.bin"
"$NIXIANG_PYTHON" - "$WORK/ppkd_read.bin" "$CARGO" <<'PY'
import sys
v = open(sys.argv[1], "rb").read(); c = open(sys.argv[2], "rb").read()
if len(v) != len(c) or bytes(x ^ 0xA5 for x in v) != c: raise SystemExit("PPKD decrypt != XGYX cargo")
print("PPKD readback/decrypt == cargo OK")
PY

echo "[6/7] ACE zero-entry layout audit"
"$NIXIANG_PYTHON" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile, hashlib, struct, zlib
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
def raw_read(path, info):
    with open(path, "rb") as f:
        f.seek(info.header_offset)
        h = f.read(30)
        nl, el = struct.unpack_from("<HH", h, 26)
        f.seek(info.header_offset + 30 + nl + el)
        comp = f.read(info.compress_size)
    return comp if info.compress_type == 0 else zlib.decompress(comp, -15)
ib, iff = zb.infolist(), zf.infolist()
if len(ib) != len(iff): raise SystemExit("entry count differs: %d vs %d" % (len(ib), len(iff)))
changed = []
for x, y in zip(ib, iff):
    if x.filename != y.filename: raise SystemExit("entry order/name differs: %s vs %s" % (x.filename, y.filename))
    if x.filename.startswith("META-INF/"): continue
    if (x.compress_type, x.CRC, x.compress_size, x.file_size, x.flag_bits, x.date_time) != (y.compress_type, y.CRC, y.compress_size, y.file_size, y.flag_bits, y.date_time):
        raise SystemExit("entry fields changed: %s" % x.filename)
    if x.filename in ("classes2.dex", "classes3.dex"):
        changed.append(x.filename); continue
    if hashlib.sha256(zb.read(x)).digest() != hashlib.sha256(zf.read(y)).digest():
        raise SystemExit("untouched entry content changed: %s" % x.filename)
if set(changed) != {"classes2.dex", "classes3.dex"}: raise SystemExit("unexpected changed entries: %r" % changed)
for n in ("lib/arm64-v8a/libil2cpp.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat", "AndroidManifest.xml"):
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("critical original changed: " + n)
for forbidden in ("lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json", "classes6.dex"):
    if forbidden in zf.namelist(): raise SystemExit("forbidden added entry present: " + forbidden)
d2 = raw_read(final, zf.getinfo("classes2.dex")); d3 = raw_read(final, zf.getinfo("classes3.dex"))
if len(d2) != 9280256: raise SystemExit("classes2.dex size %d" % len(d2))
if len(d3) != 602064: raise SystemExit("classes3.dex size %d" % len(d3))
for tok in (b"Ppkdc2PayloadLoader", b"Ppkdc2Hooks", b"GuardBoot", b"GuardEd25519"):
    if tok not in d3: raise SystemExit("classes3.dex missing " + tok.decode())
if b"Ppkdc2PayloadLoader" not in d2 or b"WePopActivity" not in d2: raise SystemExit("classes2.dex missing bootstrap call")
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic"):
    if bad in d2 or bad in d3: raise SystemExit("legacy marker present: " + bad.decode())
print("layout PASS: entries=%d identical names/order/fields; only classes2.dex+classes3.dex content changed; manifest/lib/assets unchanged" % len(iff))
PY

echo "[7/7] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "cargo_md5=$(md5 -q "$CARGO")"