#!/usr/bin/env bash
# 异环 1.6.0 — 星光版 ACE 零增条目布局组装：官方底包原地等长覆盖 classes3.dex + v2/v3 重签 + XGYX cargo
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YH="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YH/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="异环"
VERSION="1.6.0"
PKG="com.hottagames.yh.laohu"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_official.apk"
EXPECT_BASE_MD5="69f94215fe95ec9defe64a9db2a65f20"
OUT="$NIXIANG/08_output/$GAME"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/yh_stage"
SIGNED="$WORK/work/yh_v2v3_signed.apk"
CARGO="$YH/build/payload/cargo.bin"
BOOT_SMALI="$YH/build/bootstrap/smali"
[ -f "$BASE" ] || { echo "ERROR: missing $BASE" >&2; exit 1; }
for f in "$CARGO" "$BOOT_SMALI/com/starry/magic/yh/YhPayloadLoader.smali"; do [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -f "$FINAL" "$SIGNED"

echo "[1/6] classes3.dex equal-length overlay (bootstrap + GameApplication.onCreate)"
"$NIXIANG_PYTHON" "$YH/scripts/yh_dex_overlay.py" --base "$BASE" --bootstrap-smali "$BOOT_SMALI" \
  --out "$WORK/yh_overlay.apk" --work "$WORK/overlay_work" --java "$NIXIANG_JAVA17/bin/java.exe" --api 29
echo "[1b/6] classes5.dex equal-length overlay (TapTap 改包法: TapSignKit.getSign 官方 MD5 + LoginTypes WEB)"
"$NIXIANG_PYTHON" "$YH/scripts/yh_tap_patch.py" --apk-in "$WORK/yh_overlay.apk" \
  --out "$WORK/yh_overlay_tap.apk" --work "$WORK/tap_work" --java "$NIXIANG_JAVA17/bin/java.exe" --api 29

echo "[2/6] sign v2+v3 only (official has no v1 META-INF entries)"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled false --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/yh_overlay_tap.apk"

echo "[3/6] insert XGYX cargo into APK Signing Block"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[4/6] verify signature/container/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 24 --max-sdk-version 34 "$FINAL" | sed -n "1,16p"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YH" --game-id yh --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[5/6] static ACE layout assertions (1720 entries identical metadata; only classes3.dex + classes5.dex content changed)"
"$NIXIANG_PYTHON" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib, struct, zlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
ib, iff = zb.infolist(), zf.infolist()
def raw_read(path, info):
    with open(path, "rb") as f:
        f.seek(info.header_offset)
        h = f.read(30)
        nl, el = struct.unpack_from("<HH", h, 26)
        f.seek(info.header_offset + 30 + nl + el)
        comp = f.read(info.compress_size)
    return comp if info.compress_type == 0 else zlib.decompress(comp, -15)
if len(ib) != len(iff): raise SystemExit("entry count differs: %d vs %d" % (len(ib), len(iff)))
changed = []
for x, y in zip(ib, iff):
    if x.filename != y.filename: raise SystemExit("entry order/name differs: %s vs %s" % (x.filename, y.filename))
    if (x.compress_type, x.CRC, x.compress_size, x.file_size, x.flag_bits, x.date_time) != (y.compress_type, y.CRC, y.compress_size, y.file_size, y.flag_bits, y.date_time):
        raise SystemExit("entry fields changed: %s" % x.filename)
    if x.filename in ("classes3.dex", "classes5.dex"):
        changed.append(x.filename)
        continue
    if hashlib.sha256(zb.read(x)).digest() != hashlib.sha256(zf.read(y)).digest():
        raise SystemExit("untouched entry content changed: %s" % x.filename)
if set(changed) != {"classes3.dex", "classes5.dex"}: raise SystemExit("unexpected changed entries: %r" % changed)
d3 = raw_read(final, zf.getinfo("classes3.dex"))
if len(d3) != 7780440: raise SystemExit("classes3.dex size != 7780440: %d" % len(d3))
for tok in (b"YhPayloadLoader", b"YhHooks", b"GuardBoot", b"GuardEd25519", b"yh_app_name"):
    if tok not in d3: raise SystemExit("classes3.dex missing token " + tok.decode())
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic"):
    if bad in d3: raise SystemExit("classes3.dex contains legacy marker " + bad.decode())
d5 = raw_read(final, zf.getinfo("classes5.dex"))
if len(d5) != 7660576: raise SystemExit("classes5.dex size != 7660576: %d" % len(d5))
if b"2b252b43c7b2a489d32f11ceb6283fd3" not in d5: raise SystemExit("classes5.dex missing official cert MD5")
if b"TapSignKit" not in d5 or b"LoginTypes" not in d5: raise SystemExit("classes5.dex TapTap anchor missing")
names = set(zf.namelist())
for forbidden in ("lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if forbidden in names: raise SystemExit("forbidden added entry present: " + forbidden)
if "AndroidManifest.xml" in names:
    m_ok = hashlib.sha256(zb.read("AndroidManifest.xml")).digest() == hashlib.sha256(zf.read("AndroidManifest.xml")).digest()
    if not m_ok: raise SystemExit("AndroidManifest.xml changed")
print("layout PASS: entries=%d unchanged_meta, only classes3.dex+classes5.dex content changed, manifest byte-identical" % len(iff))
PY
"$NIXIANG_BUILD_TOOLS/aapt2.exe" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt" 2>/dev/null || "$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt"
grep -q "com.epicgames.unreal.GameApplication" "$WORK/final_manifest.txt" || { echo "ERROR: GameApplication missing" >&2; exit 1; }
if grep -q "YhInitProvider" "$WORK/final_manifest.txt"; then echo "ERROR: YhInitProvider unexpectedly in manifest" >&2; exit 1; fi
echo "manifest ok: official Application kept, no provider added"

echo "[6/6] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "cargo_md5=$(md5 -q "$CARGO")"
