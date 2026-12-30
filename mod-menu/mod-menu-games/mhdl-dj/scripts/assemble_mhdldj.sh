#!/usr/bin/env bash
# 蛮荒大陆 1.0（TapTap，雷电-2 拉取）—— mhdldj 私有新菜单星光版外科组装 + 签名 + XGYX 载荷 + Guard verify。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MHDL_DJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MHDL_DJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="蛮荒大陆"
VERSION="1.0"
PKG="com.hegu.dnf.test"
BASE="$NIXIANG/02_apks/$GAME/蛮荒大陆_1.0_official_from_emulator-5558.apk"
EXPECT_BASE_SHA256="0f2b38f9ee1fce763b51c9ebcb7d5940d187b0e1247de6b553cd4e7f2190f22c"
EXPECT_ASSEMBLY_SHA256="2837d2029819cf91e42039364411deedbb31cf07c1a07e93e5664ee3e2c9ec93"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/mhdldj_stage"
PY="${NIXIANG_PYTHON:-python}"
VARIANT="$(cat "$MHDL_DJ/build/payload/variant.txt" 2>/dev/null || echo release)"
if [ "$VARIANT" = "diag" ]; then
  UNSIGNED="$OUT/${GAME}_${VERSION}_mhdldj-diag-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_mhdldj-diag-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_mhdldj-diag.apk"
else
  UNSIGNED="$OUT/${GAME}_${VERSION}_mhdldj-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_mhdldj-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_mhdldj-releaseSigned.apk"
fi
DEX_BOOT="$MHDL_DJ/build/bootstrap/classes2.dex"
PAYLOAD="$MHDL_DJ/build/payload/menu.apk"
GUARD_SO="$MHDL_DJ/build/payload/libstarryguard.so"
CARGO="$MHDL_DJ/build/payload/cargo.bin"
PIN="$MHDL_DJ/build/payload/starry_guard_pin.json"
HOOK_SO="$MHDL_DJ/build/payload/libmhdldj_hook.so"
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
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/mod-menu-games/mhdl-dj/scripts/patch_manifest_mhdldj.py")" "$(cygpath -m "$WORK/official_manifest.xml")" "$(cygpath -m "$WORK/AndroidManifest.xml")"

echo "[2/6] merge APK (manifest + classes2 bootstrap + Guard v2)"
"$PY" "$(cygpath -m "$MHDL_DJ/scripts/merge_apk_mhdldj.py")" --base "$(cygpath -m "$BASE")" --manifest "$(cygpath -m "$WORK/AndroidManifest.xml")" \
  --classes-dex "$(cygpath -m "$DEX_BOOT")" --guard-so "$(cygpath -m "$GUARD_SO")" --pin "$(cygpath -m "$PIN")" --out "$(cygpath -m "$UNSIGNED")"

echo "[3/6] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/aligned.apk"
KEYSTORE="${STARRY_KEYSTORE:-$NIXIANG/01_tools/starry_release.jks}"
KEY_ALIAS="${STARRY_KEY_ALIAS:-starry}"
if [ -z "${STARRY_KS_PASS:-}" ]; then
  if [ -n "${STARRY_KEYSTORE_PASSWORD:-}" ]; then
    STARRY_KS_PASS="$STARRY_KEYSTORE_PASSWORD"
  else
    STARRY_KS_PASS=$( "$PY" - "$NIXIANG/mod-menu/app/build.gradle" <<'PY'
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
match = re.search(r"def storePass\s*=.*?:\s*'([^']+)'", text)
if not match: raise SystemExit("store password source missing")
sys.stdout.write(match.group(1))
PY
)
  fi
fi
export STARRY_KS_PASS
export STARRY_KEY_PASS="${STARRY_KEY_PASSWORD:-$STARRY_KS_PASS}"
[ -f "$KEYSTORE" ] || { echo "ERROR: signing keystore missing: $KEYSTORE" >&2; exit 1; }
"$NIXIANG_APKSIGNER" sign --ks "$KEYSTORE" --ks-key-alias "$KEY_ALIAS" \
  --ks-pass env:STARRY_KS_PASS --key-pass env:STARRY_KEY_PASS \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/aligned.apk"

echo "[4/6] insert XGYX payload"
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/xgyx_tool.py")" insert --in "$(cygpath -m "$SIGNED")" --out "$(cygpath -m "$FINAL")" --id XGYX --value "$(cygpath -m "$CARGO")"

echo "[5/6] verify signature/container/Guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n '1,10p'
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/xgyx_tool.py")" verify "$(cygpath -m "$FINAL")" --id XGYX
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/guard_build.py")" verify --apk "$(cygpath -m "$FINAL")" --game-dir "$(cygpath -m "$MHDL_DJ")" --game-id mhdldj --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/6] static assertions"
"$PY" - "$(cygpath -m "$BASE")" "$(cygpath -m "$FINAL")" "$PKG" "$(cygpath -m "$DEX_BOOT")" "$(cygpath -m "$WORK/AndroidManifest.xml")" "$EXPECT_ASSEMBLY_SHA256"  <<'PY'
import hashlib, sys, zipfile
base, final, pkg, dex_boot, manifest_bin, exp_assembly = sys.argv[1:7]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
replaced = {'AndroidManifest.xml'}
added = set(zf.namelist()) - set(zb.namelist())
added = {n for n in added if not n.startswith('META-INF/')}
expect_added = {'classes2.dex', 'lib/armeabi-v7a/libstarryguard.so', 'assets/starry_guard_pin.json'}
if added != expect_added: raise SystemExit('unexpected added entries: %r' % sorted(added))
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n.startswith('META-INF/') or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit('base entry missing: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('untouched entry changed: ' + n)
    unchanged += 1
assembly = zf.read('assets/bin/Data/Managed/Assembly-CSharp.dll')
if hashlib.sha256(assembly).hexdigest() != exp_assembly: raise SystemExit('Assembly-CSharp.dll sha256 mismatch')
c4 = zf.read('classes2.dex')
if c4 != open(dex_boot, 'rb').read(): raise SystemExit('classes2.dex differs from bootstrap')
for token in (b'MhdlDjInitProvider', b'MhdlDjPayloadLoader', b'MhdlDjHooks', b'MhdlDjResourceContext', b'GuardBoot', b'GuardEd25519'):
    if token not in c4: raise SystemExit('classes2.dex missing ' + token.decode())
for bad in (b'StarryInitProvider', b'MenuService', b'Xxyx2InitProvider', b'YimoPayloadLoader', b'libstarry_magic'):
    if bad in c4: raise SystemExit('classes2.dex contains stale marker ' + bad.decode())
for bad in ('lib/armeabi-v7a/libstarry_magic.so', 'lib/armeabi-v7a/libc++_shared.so'):
    if bad in zf.namelist(): raise SystemExit('legacy/helper native leaked: ' + bad)
mb = open(manifest_bin, 'rb').read()
for must in ('com.starry.magic.mhdldj.MhdlDjInitProvider', 'com.hegu.dnf.test.starryinit'):
    if must.encode('utf-16-le') not in mb: raise SystemExit('patched manifest missing ' + must)
for must_not in ('com.starry.magic.StarryInitProvider', 'com.starry.magic.menu.MenuService'):
    if must_not.encode('utf-16-le') in mb: raise SystemExit('patched manifest contains old marker ' + must_not)
print('verify: unchanged=%d replaced=%s added=%s Assembly-CSharp=%s' % (unchanged, sorted(replaced), sorted(added), hashlib.sha256(assembly).hexdigest()[:16]))
PY
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt"
"$PY" - "$(cygpath -m "$WORK/final_manifest.txt")" <<'PY'
import sys
t = open(sys.argv[1], encoding='utf-8', errors='replace').read()
for c in ('com.starry.magic.mhdldj.MhdlDjInitProvider','com.hegu.dnf.test.starryinit','com.etond.utility.so.SoApplication','com.example.administrator.myapplication.BaseActivity'):
    if c not in t: raise SystemExit('final manifest missing: ' + c)
print('final manifest ok: provider + official application/activity kept')
PY

echo "[done] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "guard_so_sha256=$(sha256sum "$GUARD_SO" | awk '{print $1}')"
echo "menu_apk_sha256=$(sha256sum "$PAYLOAD" | awk '{print $1}')"
echo "hook_so_sha256=$(sha256sum "$HOOK_SO" | awk '{print $1}')"