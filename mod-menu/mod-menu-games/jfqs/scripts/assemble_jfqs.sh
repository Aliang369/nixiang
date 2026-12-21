#!/usr/bin/env bash
# 疾风骑士 70.0.4 — 星光版外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
JFQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$JFQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="疾风骑士"
VERSION="70.0.4"
PKG="com.emay.wxsy.topon"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_official.apk"
EXPECT_BASE_MD5="433b0af30848436315618c316e554fc3"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_jfqs-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_jfqs-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/jfqs_stage"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$JFQS/build/bootstrap/classes15.dex"
DEX13="$JFQS/build/patched/classes13.dex"
DEX14="$JFQS/build/patched/classes14.dex"
PAYLOAD="$JFQS/build/payload/menu.apk"
GUARD_SO="$JFQS/build/payload/libstarryguard.so"
CARGO="$JFQS/build/payload/cargo.bin"
PIN="$JFQS/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$DEX13" "$DEX14" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/8] manifest provider (first child; official Application/Factory kept)"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"):
        continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name, date_time=info.date_time)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
    zi.external_attr = info.external_attr
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
"$JAVA_BIN" -Xmx2g -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
for must in ("com.mar.sdk.MARApplication", "com.mar.sdk.MarMainActivity", "androidx.core.app.CoreComponentFactory"):
    if must not in t: raise SystemExit("official manifest baseline missing: " + must)
if "com.starry.magic.jfqs.JfqsInitProvider" in t: raise SystemExit("provider unexpectedly already present")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.jfqs.JfqsInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="100" />\n') % pkg
start = t.find("<application")
if start < 0: raise SystemExit("application tag missing")
end = t.find(">", start)
if end < 0: raise SystemExit("application open tag end missing")
t = t[:end + 1] + prov + t[end + 1:]
p.write_text(t, encoding="utf-8")
PY
"$JAVA_BIN" -Xmx2g -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[2/8] merge APK (replace classes13/14 + Manifest; add classes15/Guard/pin)"
"$PY" "$JFQS/scripts/merge_apk_jfqs.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --dex13 "$DEX13" --dex14 "$DEX14" --bootstrap "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/8] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/8] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/8] verify signature/container"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$JFQS" --game-id jfqs --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/8] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml", "classes13.dex", "classes14.dex"}
added_expected = {"classes15.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit("missing base entry: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit("unexpected added entries: %r" % sorted(extra))
for critical in ("classes.dex", "resources.arsc", "lib/arm64-v8a/libil2cpp.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat"):
    if critical in replaced or critical in extra: raise SystemExit("critical original entry changed: " + critical)
c15 = zf.read("classes15.dex")
for token in (b"JfqsInitProvider", b"JfqsPayloadLoader", b"JfqsHooks", b"jfqs_app_name", b"GuardBoot", b"GuardEd25519"):
    if token not in c15: raise SystemExit("classes15 missing " + token.decode())
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic"):
    if bad in c15: raise SystemExit("classes15 contains legacy marker " + bad.decode())
c13, c14 = zf.read("classes13.dex"), zf.read("classes14.dex")
if b"e28a5f390ab1a7590a032f05b3fde72a" not in c13: raise SystemExit("official cert md5 backfill missing in classes13")
if b"Lcom/taptap/sdk/login/impl/utils/ClientLoginUtils;" not in c14: raise SystemExit("classes14 TapTap login class missing")
for n in ("classes13.dex", "classes14.dex", "classes15.dex"):
    print("  %s size=%d sha256=%s" % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print("verify: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.emay.wxsy.topon.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.jfqs.JfqsInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.mar.sdk.MARApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: official Application unexpectedly changed" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: official factory unexpectedly changed" >&2; exit 1; }
echo "manifest ok: provider + official Application/Factory kept"

echo "[7/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5 -q "$JFQS/build/payload/libjfqs_hook.so")"
echo "menu_apk_md5=$(md5 -q "$PAYLOAD")"
