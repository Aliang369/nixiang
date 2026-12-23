#!/usr/bin/env bash
# 伊莫 1.2.0 TapTap 官方原版 → 新 mod-menu 私有工程外科组装、签名、XGYX、Guard verify。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YIMO="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YIMO/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="伊莫"
VERSION="1.2.0"
PKG="com.x.yimoo.official"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_taptap_official.apk"
EXPECT_BASE_MD5="0952bca84d6ef28681539053ae4ecba7"
EXPECT_BASE_SHA256="76c4a5650a5281d0ce8c41e581a31fd077840d883743676c995ea4ad2c1d21e3"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/yimo120_stage"
APKSIGNER="$NIXIANG_APKSIGNER"
PY="${NIXIANG_PYTHON:-python}"
for f in "$BASE" "$YIMO/build/bootstrap/classes2.dex" "$YIMO/build/bootstrap/classes3.dex" \
         "$YIMO/build/payload/menu.apk" "$YIMO/build/payload/libstarryguard.so" \
         "$YIMO/build/payload/libyimo_hook.so" "$YIMO/build/payload/cargo.bin" \
         "$YIMO/build/payload/starry_guard_pin.json"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT_MD5="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT_MD5" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT_MD5 != $EXPECT_BASE_MD5" >&2; exit 1; }
GOT_SHA="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT_SHA" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256 mismatch" >&2; exit 1; }
VARIANT="$(cat "$YIMO/build/payload/variant.txt" 2>/dev/null || echo release)"
if [ "$VARIANT" = "diag" ]; then
  UNSIGNED="$OUT/${GAME}_${VERSION}_yimo-diag-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_yimo-diag-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_yimo-diag.apk"
else
  UNSIGNED="$OUT/${GAME}_${VERSION}_yimo-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_yimo-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_yimo-releaseSigned.apk"
fi
mkdir -p "$OUT" "$WORK"
rm -f "$UNSIGNED" "$SIGNED" "$FINAL" "$FINAL.idsig"

echo "[1/7] extract official AndroidManifest.xml and binary patch"
"$PY" - "$BASE" "$WORK/official_manifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY
"$PY" "$NIXIANG/04_scripts/伊莫/patch_yimo_manifest_120.py" "$WORK/official_manifest.xml" "$WORK/AndroidManifest.xml"

echo "[2/7] merge APK (manifest + classes2 bootstrap + classes3 killer + Guard + pin)"
"$PY" "$YIMO/scripts/merge_apk_yimo.py" --base "$BASE" --manifest "$WORK/AndroidManifest.xml" \
  --bootstrap "$YIMO/build/bootstrap/classes2.dex" --killer "$YIMO/build/bootstrap/classes3.dex" \
  --guard-so "$YIMO/build/payload/libstarryguard.so" --pin "$YIMO/build/payload/starry_guard_pin.json" --out "$UNSIGNED"

echo "[3/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/aligned.apk"
"$APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/aligned.apk"

echo "[4/7] insert XGYX payload"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$YIMO/build/payload/cargo.bin"

echo "[5/7] verify signature/container/Guard"
"$APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n '1,12p'
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
if [ "$VARIANT" = "diag" ]; then
  "$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YIMO" --game-id ym --package "$PKG" --apksigner "$APKSIGNER"
else
  "$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YIMO" --game-id ym --package "$PKG" --release --apksigner "$APKSIGNER"
fi

echo "[6/7] static assertions (only manifest replaced; four entries added; critical binaries untouched)"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1:4]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml"}
added_expected = {"classes2.dex", "classes3.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit("missing base entry: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit("unexpected added entries: %r" % sorted(extra))
for critical in ("resources.arsc", "lib/arm64-v8a/libil2cpp.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat", "lib/arm64-v8a/libunity.so", "lib/arm64-v8a/libxlua.so", "assets/cvs/res/lua/LuaScripts.xdf"):
    if critical in replaced or critical in extra: raise SystemExit("critical original entry changed: " + critical)
c2, c3 = zf.read("classes2.dex"), zf.read("classes3.dex")
for token in (b"YimoInitProvider", b"YimoPayloadLoader", b"YimoHooks", b"StarryAppComponentFactory", b"GuardBoot", b"GuardEd25519", b"yimo_app_name"):
    if token not in c2: raise SystemExit("classes2 missing " + token.decode())
if b"KillerApplication193" not in c3: raise SystemExit("classes3 killer missing")
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic", b"MenuService"):
    if bad in c2: raise SystemExit("classes2 contains legacy marker " + bad.decode())
for n in ("classes.dex", "classes2.dex", "classes3.dex"):
    print("  %s size=%d sha256=%s" % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print("verify: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PY

echo "[7/7] manifest readback + summary"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt"
grep -q 'com.x.yimoo.official.starryinit' "$WORK/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.yimo.YimoInitProvider' "$WORK/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.starry.magic.sign.StarryAppComponentFactory' "$WORK/final_manifest.txt" || { echo "ERROR: private factory missing" >&2; exit 1; }
grep -q 'com.netease.nis.wrapper.MyApplication' "$WORK/final_manifest.txt" || { echo "ERROR: official Application unexpectedly changed" >&2; exit 1; }
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "variant=$VARIANT"
