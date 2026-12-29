#!/usr/bin/env bash
# 冒险与征途 1.5.9（TapTap，雷电-2 拉取）—— mxyzt 私有新菜单星光版外科组装 + 签名 + XGYX 载荷 + Guard verify。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MXYZT="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MXYZT/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="冒险与征途"
VERSION="1.5.9"
PKG="com.mxyzt.gzmy"
BASE="$NIXIANG/02_apks/$GAME/冒险与征途_1.5.9_taptap_official_from_device.apk"
EXPECT_BASE_SHA256="b4f885fc20c5c96dfe7bd15c68b3936bbda2da2fcee6ad18337369d767d21a67"
EXPECT_LIBIL2CPP_SHA256="d3bcea8f0dc76e007436e37f783541ec2a345a9123f767ff58c2690103753298"
EXPECT_METADATA_SHA256="0cdea2cb18965bdb7ab1d819eb964ea328634ab15870612e05825d9751512ba0"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/mxyzt_stage"
PY="${NIXIANG_PYTHON:-python}"
VARIANT="$(cat "$MXYZT/build/payload/variant.txt" 2>/dev/null || echo release)"
if [ "$VARIANT" = "diag" ]; then
  UNSIGNED="$OUT/${GAME}_${VERSION}_mxyzt-diag-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_mxyzt-diag-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_mxyzt-diag.apk"
else
  UNSIGNED="$OUT/${GAME}_${VERSION}_mxyzt-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_mxyzt-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_mxyzt-releaseSigned.apk"
fi
DEX_BOOT="$MXYZT/build/bootstrap/classes4.dex"
PAYLOAD="$MXYZT/build/payload/menu.apk"
GUARD_SO="$MXYZT/build/payload/libstarryguard.so"
CARGO="$MXYZT/build/payload/cargo.bin"
PIN="$MXYZT/build/payload/starry_guard_pin.json"
HOOK_SO="$MXYZT/build/payload/libmxyzt_hook.so"
for f in "$BASE" "$DEX_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$HOOK_SO"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT != $EXPECT_BASE_SHA256" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -f "$UNSIGNED" "$SIGNED" "$FINAL" "$FINAL.idsig"

echo "[1/6] extract official AndroidManifest.xml + patch provider (binary)"
"$PY" - "$(cygpath -m "$BASE")" "$(cygpath -m "$WORK/official_manifest.xml")" <<'PY'
import sys, zipfile
open(sys.argv[2], 'wb').write(zipfile.ZipFile(sys.argv[1]).read('AndroidManifest.xml'))
PY
"$PY" "$(cygpath -m "$NIXIANG/04_scripts/冒险与征途/patch_mxyzt_manifest.py")" "$(cygpath -m "$WORK/official_manifest.xml")" "$(cygpath -m "$WORK/AndroidManifest.xml")"

echo "[2/6] merge APK (manifest + classes4 bootstrap + Guard v2)"
"$PY" "$(cygpath -m "$MXYZT/scripts/merge_apk_mxyzt.py")" --base "$(cygpath -m "$BASE")" --manifest "$(cygpath -m "$WORK/AndroidManifest.xml")" \
  --classes-dex "$(cygpath -m "$DEX_BOOT")" --guard-so "$(cygpath -m "$GUARD_SO")" --pin "$(cygpath -m "$PIN")" --out "$(cygpath -m "$UNSIGNED")"

echo "[3/6] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/aligned.apk"

echo "[4/6] insert XGYX payload"
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/xgyx_tool.py")" insert --in "$(cygpath -m "$SIGNED")" --out "$(cygpath -m "$FINAL")" --id XGYX --value "$(cygpath -m "$CARGO")"

echo "[5/6] verify signature/container/Guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n '1,10p'
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/xgyx_tool.py")" verify "$(cygpath -m "$FINAL")" --id XGYX
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/guard_build.py")" verify --apk "$(cygpath -m "$FINAL")" --game-dir "$(cygpath -m "$MXYZT")" --game-id mxyzt --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/6] static assertions"
"$PY" - "$(cygpath -m "$BASE")" "$(cygpath -m "$FINAL")" "$PKG" "$(cygpath -m "$DEX_BOOT")" "$(cygpath -m "$WORK/AndroidManifest.xml")" "$EXPECT_LIBIL2CPP_SHA256" "$EXPECT_METADATA_SHA256" <<'PY'
import hashlib, sys, zipfile
base, final, pkg, dex_boot, manifest_bin, exp_lib, exp_meta = sys.argv[1:8]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
replaced = {'AndroidManifest.xml'}
added = set(zf.namelist()) - set(zb.namelist())
added = {n for n in added if not n.startswith('META-INF/')}
expect_added = {'classes4.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'}
if added != expect_added: raise SystemExit('unexpected added entries: %r' % sorted(added))
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n.startswith('META-INF/') or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit('base entry missing: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('untouched entry changed: ' + n)
    unchanged += 1
lib = zf.read('lib/arm64-v8a/libil2cpp.so')
if hashlib.sha256(lib).hexdigest() != exp_lib: raise SystemExit('libil2cpp sha256 mismatch')
meta = zf.read('assets/bin/Data/Managed/Metadata/global-metadata.dat')
if hashlib.sha256(meta).hexdigest() != exp_meta: raise SystemExit('global-metadata sha256 mismatch')
c4 = zf.read('classes4.dex')
if c4 != open(dex_boot, 'rb').read(): raise SystemExit('classes4.dex differs from bootstrap')
for token in (b'MxyztInitProvider', b'MxyztPayloadLoader', b'MxyztHooks', b'MxyztResourceContext', b'GuardBoot', b'GuardEd25519'):
    if token not in c4: raise SystemExit('classes4.dex missing ' + token.decode())
for bad in (b'StarryInitProvider', b'MenuService', b'Xxyx2InitProvider', b'YimoPayloadLoader', b'libstarry_magic'):
    if bad in c4: raise SystemExit('classes4.dex contains stale marker ' + bad.decode())
for bad in ('lib/arm64-v8a/libstarry_magic.so', 'lib/arm64-v8a/libc++_shared.so'):
    if bad in zf.namelist(): raise SystemExit('legacy/helper native leaked: ' + bad)
mb = open(manifest_bin, 'rb').read()
for must in ('com.starry.magic.mxyzt.MxyztInitProvider', 'com.mxyzt.gzmy.starryinit'):
    if must.encode('utf-16-le') not in mb: raise SystemExit('patched manifest missing ' + must)
for must_not in ('com.starry.magic.StarryInitProvider', 'com.starry.magic.menu.MenuService'):
    if must_not.encode('utf-16-le') in mb: raise SystemExit('patched manifest contains old marker ' + must_not)
print('verify: unchanged=%d replaced=%s added=%s libil2cpp=%s' % (unchanged, sorted(replaced), sorted(added), hashlib.sha256(lib).hexdigest()[:16]))
PY
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt"
"$PY" - "$(cygpath -m "$WORK/final_manifest.txt")" <<'PY'
import sys
t = open(sys.argv[1], encoding='utf-8', errors='replace').read()
for c in ('com.starry.magic.mxyzt.MxyztInitProvider','com.mxyzt.gzmy.starryinit','com.hdwj.afk.MainApplication','androidx.core.app.CoreComponentFactory','com.hdwj.afk.MainActivity'):
    if c not in t: raise SystemExit('final manifest missing: ' + c)
print('final manifest ok: provider + official application/componentFactory/activity kept')
PY

echo "[done] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "guard_so_sha256=$(sha256sum "$GUARD_SO" | awk '{print $1}')"
echo "menu_apk_sha256=$(sha256sum "$PAYLOAD" | awk '{print $1}')"
echo "hook_so_sha256=$(sha256sum "$HOOK_SO" | awk '{print $1}')"