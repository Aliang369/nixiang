#!/usr/bin/env bash
# 魂坠深境 1.2.0 TapTap 官方原版 → 新 mod-menu 私有工程外科组装、签名、XGYX、Guard verify。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
HZSJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$HZSJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="魂坠深境"
VERSION="1.2.0"
PKG="com.chillyroom.containerofsoul.yw"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_taptap_official.apk"
EXPECT_BASE_MD5="42c1744d2714c4946bd47c1c27d0ddf1"
EXPECT_BASE_SHA256="de4b62c365c7931a928edc4944b6cc7546065751a0925ab6ced988bc04e4ef08"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/hzsj120_stage"
APKSIGNER="$NIXIANG_APKSIGNER"
PY="$NIXIANG_PYTHON"
for f in "$BASE" "$HZSJ/build/bootstrap/classes5.dex" "$HZSJ/build/bootstrap/classes6.dex" \
         "$HZSJ/build/patched/out_classes3.dex" \
         "$HZSJ/build/payload/menu.apk" "$HZSJ/build/payload/libstarryguard.so" \
         "$HZSJ/build/payload/libhzsj_hook.so" "$HZSJ/build/payload/cargo.bin" \
         "$HZSJ/build/payload/starry_guard_pin.json"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT_MD5="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT_MD5" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT_MD5 != $EXPECT_BASE_MD5" >&2; exit 1; }
GOT_SHA="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT_SHA" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256 mismatch" >&2; exit 1; }
UNSIGNED="$OUT/${GAME}_${VERSION}_hzsj-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_hzsj-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_hzsj-releaseSigned.apk"
mkdir -p "$OUT" "$WORK"
rm -f "$UNSIGNED" "$SIGNED" "$FINAL" "$FINAL.idsig"

echo "[1/7] extract official AndroidManifest.xml and binary patch"
"$PY" - "$BASE" "$WORK/official_manifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY
"$PY" "$NIXIANG/04_scripts/魂坠深境/patch_hzsj_manifest_120.py" "$WORK/official_manifest.xml" "$WORK/AndroidManifest.xml"

echo "[2/7] merge APK (manifest + classes3 TapTap patch + classes5 bootstrap + classes6 killer + Guard + pin)"
"$PY" "$HZSJ/scripts/merge_apk_hzsj.py" --base "$BASE" --manifest "$WORK/AndroidManifest.xml" \
  --classes3 "$HZSJ/build/patched/out_classes3.dex" \
  --bootstrap "$HZSJ/build/bootstrap/classes5.dex" --killer "$HZSJ/build/bootstrap/classes6.dex" \
  --guard-so "$HZSJ/build/payload/libstarryguard.so" --pin "$HZSJ/build/payload/starry_guard_pin.json" --out "$UNSIGNED"

echo "[3/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/aligned.apk"
"$APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/aligned.apk"

echo "[4/7] insert XGYX payload"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$HZSJ/build/payload/cargo.bin"

echo "[5/7] verify signature/container/Guard"
"$APKSIGNER" verify --verbose --print-certs --min-sdk-version 23 "$FINAL" | sed -n '1,12p'
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$HZSJ" --game-id hzsj --package "$PKG" --release --apksigner "$APKSIGNER"

echo "[6/7] static assertions (manifest + classes3 replaced; four entries added; critical binaries untouched)"
"$PY" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile, hashlib
base, final = sys.argv[1:3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml", "classes3.dex"}
added_expected = {"classes5.dex", "classes6.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit("missing base entry: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit("unexpected added entries: %r" % sorted(extra))
for critical in ("resources.arsc", "lib/arm64-v8a/libil2cpp.so", "lib/arm64-v8a/libunity.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat", "classes.dex", "classes2.dex", "classes4.dex"):
    if critical in replaced or critical in extra: raise SystemExit("critical original entry changed: " + critical)
c3 = zf.read("classes3.dex")
c5, c6 = zf.read("classes5.dex"), zf.read("classes6.dex")
for token in (b"HzsjInitProvider", b"HzsjPayloadLoader", b"HzsjHooks", b"StarryAppComponentFactory", b"GuardBoot", b"GuardEd25519", b"hzsj_app_name"):
    if token not in c5: raise SystemExit("classes5 missing " + token.decode())
if b"KillerApplication193" not in c6: raise SystemExit("classes6 killer missing")
if b"com.taptap.sdk.act1on" not in c3: raise SystemExit("classes3 TapTap act1on patch missing")
if b"com.taptap.sdk.action" in c3: raise SystemExit("classes3 TapTap action string still present")
for bad in (b"StarryInitProvider", b"libstarry_magic", b"MenuService"):
    if bad in c5: raise SystemExit("classes5 contains legacy marker " + bad.decode())
for n in ("classes.dex", "classes2.dex", "classes3.dex", "classes4.dex", "classes5.dex", "classes6.dex"):
    print("  %s size=%d sha256=%s" % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print("verify: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PY

echo "[7/7] manifest readback + summary"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt"
grep -q 'com.chillyroom.containerofsoul.yw.starryinit' "$WORK/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.hzsj.HzsjInitProvider' "$WORK/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.starry.magic.sign.StarryAppComponentFactory' "$WORK/final_manifest.txt" || { echo "ERROR: private factory missing" >&2; exit 1; }
grep -q 'com.chillyroomsdk.sdkbridge.BasePlayerApplication' "$WORK/final_manifest.txt" || { echo "ERROR: official Application unexpectedly changed" >&2; exit 1; }
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
