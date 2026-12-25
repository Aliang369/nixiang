#!/usr/bin/env bash
# 火力苏打 1.42.2327580 — 星光版外科组装 + 签名 + XGYX 载荷（新 mod-menu 私有工程 hlsd）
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
UNSIGNED="$OUT/${GAME}_${VERSION}_hlsd-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_hlsd-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/hlsd_stage"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
DEX_BOOT="$HLSD/build/bootstrap/classes3.dex"
PAYLOAD="$HLSD/build/payload/menu.apk"
GUARD_SO="$HLSD/build/payload/libstarryguard.so"
CARGO="$HLSD/build/payload/cargo.bin"
PIN="$HLSD/build/payload/starry_guard_pin.json"
for f in "$BASE" "$DEX_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"
echo "[1/6] manifest provider"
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
for must in ('com.ace.gshell.AceApplication', 'com.xindong.t3game.GamePlayerActivity', 'androidx.core.app.CoreComponentFactory'):
    if must not in t: raise SystemExit('official manifest missing: ' + must)
if 'com.starry.magic.hlsd.HlsdInitProvider' in t: raise SystemExit('provider already present')
m = re.search(r'<application\b[^>]*>', t)
if not m: raise SystemExit('application start tag not found')
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.hlsd.HlsdInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="100" />\n' % pkg)
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding='utf-8')
first = t.find('<provider')
ours = t.find('HlsdInitProvider')
if first < 0 or ours < first or t.find('</provider>', first) < ours: raise SystemExit('provider is not first')
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], 'wb').write(zipfile.ZipFile(sys.argv[1]).read('AndroidManifest.xml'))
PY
echo "[2/6] merge APK"
"$PY" "$HLSD/scripts/merge_apk_hlsd.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --bootstrap "$DEX_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"
echo "[3/6] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"
echo "[4/6] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"
echo "[5/6] verify signature/container/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$HLSD" --game-id hlsd --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
echo "[6/6] static assertions"
"$PY" - "$BASE" "$FINAL" "$DEX_BOOT" "$WORK/mini_dec/AndroidManifest.xml" <<'PY'
import sys, zipfile, hashlib
base, final, dex_boot, manifest_txt = sys.argv[1:5]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n in ('AndroidManifest.xml',) or n.startswith('META-INF/'): continue
    if n not in zf.namelist(): raise SystemExit('base entry removed: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('untouched entry changed: ' + n)
for n in ('classes3.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'):
    if n not in zf.namelist(): raise SystemExit('new entry missing: ' + n)
if zf.read('classes3.dex') != open(dex_boot, 'rb').read(): raise SystemExit('classes3.dex differs from bootstrap')
c3 = zf.read('classes3.dex')
for token in (b'HlsdInitProvider', b'HlsdPayloadLoader', b'HlsdHooks', b'HlsdResourceContext'):
    if token not in c3: raise SystemExit('classes3.dex missing ' + token.decode())
for bad in (b'DfgylInitProvider', b'StarryInitProvider', b'libwbmod.so'):
    if bad in c3: raise SystemExit('classes3.dex contains stale marker ' + bad.decode())
lib = zf.read('lib/arm64-v8a/libil2cpp.so')
if hashlib.sha256(lib).hexdigest() != '1af738cf53566ebdc3b188c21b8686471272eb5de327281b3235b3e94125b48e': raise SystemExit('libil2cpp.so sha256 mismatch')
meta = zf.read('assets/bin/Data/Managed/Metadata/global-metadata.dat')
if hashlib.sha256(meta).hexdigest() != '5fb1179fee1e7ea69f6c16b7b564df27f1f83e3ac2d50cba087beb080f17bb0e': raise SystemExit('global-metadata.dat sha256 mismatch')
t = open(manifest_txt, encoding='utf-8').read()
for must in ('com.starry.magic.hlsd.HlsdInitProvider', 'com.ace.gshell.AceApplication', 'com.xindong.t3game.GamePlayerActivity', 'androidx.core.app.CoreComponentFactory'):
    if must not in t: raise SystemExit('manifest missing ' + must)
print('verify: original entries untouched; markers ok; classes3=%d libil2cpp_sha256=%s' % (len(c3), hashlib.sha256(lib).hexdigest()[:16]))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
"$PY" - "$WORK/work/final_manifest.txt" <<'PY'
from pathlib import Path
import sys
t = Path(sys.argv[1]).read_text(encoding='utf-8', errors='replace')
for c in ('com.xd.t3game.starryinit', 'com.starry.magic.hlsd.HlsdInitProvider', 'com.ace.gshell.AceApplication', 'com.xindong.t3game.GamePlayerActivity', 'androidx.core.app.CoreComponentFactory'):
    if c not in t: raise SystemExit('final manifest missing: ' + c)
print('final manifest ok: provider + official application/activity/factory kept')
PY
echo "[done] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "hook_so_sha256=$(sha256sum "$GUARD_SO" | awk '{print $1}')"
echo "menu_apk_sha256=$(sha256sum "$PAYLOAD" | awk '{print $1}')"
