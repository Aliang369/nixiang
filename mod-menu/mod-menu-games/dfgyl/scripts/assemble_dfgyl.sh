#!/usr/bin/env bash
# 东方归言录 6.6.0 — 星光版外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DFGYL="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$DFGYL/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="东方归言录"
VERSION="6.6.0"
PKG="com.gg.touhoulw"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_官方原版.apk"
EXPECT_BASE_SHA256="36edf5942e1bb817e23f70f1f79f384d727ef4faf209d5b9bdedcd33a6346b6a"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_dfgyl-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_dfgyl-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/dfgyl_stage"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
DEX_BOOT="$DFGYL/build/bootstrap/classes2.dex"
PATCHED_DEX="$DFGYL/build/signature/classes.dex"
PAYLOAD="$DFGYL/build/payload/menu.apk"
GUARD_SO="$DFGYL/build/payload/libstarryguard.so"
CARGO="$DFGYL/build/payload/cargo.bin"
PIN="$DFGYL/build/payload/starry_guard_pin.json"
for f in "$BASE" "$DEX_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT != $EXPECT_BASE_SHA256" >&2; exit 1; }
mkdir -p "$OUT" "$WORK" "$DFGYL/build/signature"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/7] manifest provider"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ('AndroidManifest.xml', 'resources.arsc', 'classes.dex')
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], 'w')
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith('res/'): continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name)
    zi.compress_type = zipfile.ZIP_STORED if name == 'resources.arsc' else zipfile.ZIP_DEFLATED
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import re, sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding='utf-8')
for must in ('com.gg.touhoulw.LastWorldApplicaton', 'com.gg.touhoulw.LWMainActivity', 'androidx.core.app.CoreComponentFactory'):
    if must not in t: raise SystemExit('official manifest missing: ' + must)
if 'com.starry.magic.dfgyl.DfgylInitProvider' in t: raise SystemExit('provider already present')
m = re.search(r'<application\b[^>]*>', t)
if not m: raise SystemExit('application start tag not found')
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.dfgyl.DfgylInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="100" />\n' % pkg)
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding='utf-8')
first = t.find('<provider')
ours = t.find('DfgylInitProvider')
if first < 0 or ours < first or t.find('</provider>', first) < ours: raise SystemExit('provider is not first')
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], 'wb').write(zipfile.ZipFile(sys.argv[1]).read('AndroidManifest.xml'))
PY

echo "[2/7] patch GG SDK signature fingerprint"
"$PY" - "$BASE" "$DFGYL/build/signature/original_classes.dex" <<'PY'
import sys, zipfile
open(sys.argv[2], 'wb').write(zipfile.ZipFile(sys.argv[1]).read('classes.dex'))
PY
"$PY" "$DFGYL/scripts/patch_signutil.py" --dex "$DFGYL/build/signature/original_classes.dex" --out "$PATCHED_DEX"
[ -s "$PATCHED_DEX" ] || { echo "ERROR: patched classes.dex missing" >&2; exit 1; }

echo "[3/7] merge APK"
"$PY" "$DFGYL/scripts/merge_apk_dfgyl.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes-dex "$PATCHED_DEX" --classes2 "$DEX_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[4/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[5/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[6/7] verify signature/container"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$DFGYL" --game-id dfgyl --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[7/7] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" "$PATCHED_DEX" "$DEX_BOOT" "$WORK/mini_dec/AndroidManifest.xml" <<'PY'
import sys, zipfile, hashlib
base, final, pkg, patched_dex, dex_boot, manifest_txt = sys.argv[1:7]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n in ('AndroidManifest.xml', 'classes.dex') or n.startswith('META-INF/'): continue
    if n not in zf.namelist(): raise SystemExit('base entry removed: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('untouched entry changed: ' + n)
for n in ('classes2.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'):
    if n not in zf.namelist(): raise SystemExit('new entry missing: ' + n)
if zf.read('classes.dex') != open(patched_dex, 'rb').read(): raise SystemExit('classes.dex differs from patched dex')
if zf.read('classes2.dex') != open(dex_boot, 'rb').read(): raise SystemExit('classes2.dex differs from bootstrap')
if b'84:F8:B9:6B:4A:53:E9:88:0B:14:B8:0B:AF:80:FB:6A' not in zf.read('classes.dex'): raise SystemExit('official signature fingerprint missing')
c2 = zf.read('classes2.dex')
for token in (b'DfgylInitProvider', b'DfgylPayloadLoader', b'DfgylHooks', b'DfgylResourceContext'):
    if token not in c2: raise SystemExit('classes2.dex missing ' + token.decode())
for bad in (b'ArsbdInitProvider', b'ArsbdPayloadLoader', b'ArsbdHooks', b'StarryInitProvider'):
    if bad in c2: raise SystemExit('classes2.dex contains stale marker ' + bad.decode())
for bad in ('libwbmod.so', 'libmsy-sdk.so', 'libtoolChecker.so'):
    if 'lib/arm64-v8a/' + bad in zf.namelist(): raise SystemExit('Binge helper leaked: ' + bad)
lib = zf.read('lib/arm64-v8a/libil2cpp.so')
if hashlib.sha256(lib).hexdigest() != '57d1764d5b27ea8208331374a85bec44395cf23f3cfcefb4e70001c7e98c7aab': raise SystemExit('libil2cpp.so sha256 mismatch')
meta = zf.read('assets/bin/Data/Managed/Metadata/global-metadata.dat')
if hashlib.sha256(meta).hexdigest() != '53d7e52b222415565cd12dd3706d945abc1f1be78ac4647f94cd6bf8cdd5f4d0': raise SystemExit('global-metadata.dat sha256 mismatch')
t = open(manifest_txt, encoding='utf-8').read()
for must in ('com.starry.magic.dfgyl.DfgylInitProvider', 'com.gg.touhoulw.LastWorldApplicaton', 'com.gg.touhoulw.LWMainActivity', 'androidx.core.app.CoreComponentFactory'):
    if must not in t: raise SystemExit('manifest missing ' + must)
if t.find('<provider') < 0 or 'DfgylInitProvider' not in t[t.find('<provider'):t.find('</provider>')]: raise SystemExit('provider not first in manifest')
print('verify: original entries untouched; markers ok; classes2=%d libil2cpp_sha256=%s' % (len(c2), hashlib.sha256(lib).hexdigest()[:16]))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
"$PY" - "$WORK/work/final_manifest.txt" <<'PY'
from pathlib import Path
import sys
t = Path(sys.argv[1]).read_text(encoding='utf-8', errors='replace')
for c in ('com.gg.touhoulw.starryinit', 'com.starry.magic.dfgyl.DfgylInitProvider', 'com.gg.touhoulw.LastWorldApplicaton', 'com.gg.touhoulw.LWMainActivity', 'androidx.core.app.CoreComponentFactory'):
    if c not in t: raise SystemExit('final manifest missing: ' + c)
print('final manifest ok: provider + official application/activity/factory kept')
PY

echo "[done] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "hook_so_sha256=$(sha256sum "$GUARD_SO" | awk '{print $1}')"
echo "menu_apk_sha256=$(sha256sum "$PAYLOAD" | awk '{print $1}')"