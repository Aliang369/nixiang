#!/usr/bin/env bash
# 火力苏打 1.42.2327580 — 星光版最终组装（ACE 零增条目布局：classes2.dex 等长覆盖 → v1(EXAMPLE)+v2+v3 重签 → XGYX cargo）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
HLSD="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$HLSD/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="火力苏打"
VERSION="1.42.2327580"
PKG="com.xd.t3game"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_官方原版.apk"
EXPECT_BASE_MD5="caf1f93b9a96834e4af1b2667cdc3ea3"
OUT="$NIXIANG/08_output/$GAME"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/hlsd_stage"
CARGO="$HLSD/build/payload/cargo.bin"
BOOT_DEX="$HLSD/build/bootstrap/classes3.dex"
BOOT_SMALI="$HLSD/build/bootstrap/smali"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
APKSIGNER="$NIXIANG_APKSIGNER"
for f in "$BASE" "$CARGO" "$BOOT_DEX"; do [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$BOOT_SMALI" "$WORK/overlay_work"
echo "[1/5] baksmali bootstrap"
"$JAVA_BIN" -jar "$NIXIANG/01_tools/smali/baksmali-fat.jar" d --debug-info false -o "$BOOT_SMALI" "$BOOT_DEX"
echo "[2/5] classes2.dex equal-length overlay (bootstrap)"
"$NIXIANG_PYTHON" "$HLSD/scripts/hlsd_dex_overlay.py" --base "$BASE" --bootstrap-smali "$BOOT_SMALI" --out "$WORK/overlay.apk" --work "$WORK/overlay_work" --java "$JAVA_BIN" --api 21
echo "[2b/5] classes.dex equal-length overlay (TapTap force web login)"
"$NIXIANG_PYTHON" "$HLSD/scripts/hlsd_tap_overlay.py" --apk-in "$WORK/overlay.apk" --out "$WORK/overlay_tap.apk" --work "$WORK/tap_work" --java "$JAVA_BIN" --api 21
echo "[3/5] sign v1(EXAMPLE)+v2+v3"
rm -f "$WORK/signed.apk" "$WORK/signed.apk.idsig" "$WORK/final.apk"
"$APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry --ks-pass pass:starry2026 --key-pass pass:starry2026 --v1-signing-enabled true --v1-signer-name EXAMPLE --v2-signing-enabled true --v3-signing-enabled true --out "$WORK/signed.apk" "$WORK/overlay_tap.apk"
echo "[4/5] insert XGYX cargo (pin inside)"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$WORK/signed.apk" --out "$WORK/final.apk" --id XGYX --value "$CARGO"
echo "[5/5] verify"
"$APKSIGNER" verify --min-sdk-version 22 "$WORK/final.apk"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$WORK/final.apk" --id XGYX
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$WORK/final.apk" --game-dir "$HLSD" --game-id hlsd --package "$PKG" --release --apksigner "$APKSIGNER" >/dev/null
"$NIXIANG_PYTHON" - "$BASE" "$WORK/final.apk" <<'PY'
import sys, zipfile, hashlib
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
ib, iff = zb.infolist(), zf.infolist()
assert len(ib) == len(iff) == 12292
sign_files = ('META-INF/EXAMPLE.SF', 'META-INF/EXAMPLE.RSA', 'META-INF/MANIFEST.MF')
for x, y in zip(ib, iff):
    assert x.filename == y.filename, (x.filename, y.filename)
    if x.filename in sign_files:
        continue
    assert (x.compress_type, x.CRC, x.compress_size, x.file_size, x.flag_bits, x.date_time) == (y.compress_type, y.CRC, y.compress_size, y.file_size, y.flag_bits, y.date_time), x.filename
    if x.filename in ('classes.dex', 'classes2.dex'):
        continue
    assert hashlib.sha256(zb.read(x)).digest() == hashlib.sha256(zf.read(y)).digest(), x.filename
assert zb.read('AndroidManifest.xml') == zf.read('AndroidManifest.xml')
print('layout PASS: 12292 entries, fields identical, only classes.dex + classes2.dex + META-INF sign files content changed, manifest byte-identical')
PY
cp -f "$WORK/final.apk" "$FINAL"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
