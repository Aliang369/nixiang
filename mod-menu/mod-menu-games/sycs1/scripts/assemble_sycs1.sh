#!/usr/bin/env bash
# 圣翼传说 7.8.16 定制1 新菜单 XGYX 装配：classes2 引导 + classes3 签名轨 + Provider/Factory + Guard 资产 + 签名 + XGYX。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SYCS1="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$SYCS1/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="圣翼传说"
VERSION="7.8.16"
PKG="com.aiyue.wscq"
BASE="$NIXIANG/02_apks/$GAME/7.8.16_base/base.apk"
EXPECT_BASE_MD5="0feee4da735a3535d12f447f9c1947ca"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_定制1_xgyx-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_定制1_xgyx-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_定制1_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/sycs1_stage"
APKTOOL="$NIXIANG/01_tools/apktool/apktool"
AAPT2="${NIXIANG_BUILD_TOOLS}/aapt2.exe"; [ -x "$AAPT2" ] || AAPT2="${NIXIANG_BUILD_TOOLS}/aapt2"
PY="${NIXIANG_PYTHON:-python}"
BOOT_DEX="$SYCS1/build/bootstrap/classes2.dex"
KILLER_DEX="$SYCS1/build/bootstrap/classes3.dex"
PAYLOAD="$SYCS1/build/payload/menu.apk"
GUARD_SO="$SYCS1/build/payload/libstarryguard.so"
HOOK_SO="$SYCS1/build/payload/libsycs1_hook.so"
CARGO="$SYCS1/build/payload/cargo.bin"
PIN="$SYCS1/build/payload/starry_guard_pin.json"
for f in "$BASE" "$BOOT_DEX" "$KILLER_DEX" "$PAYLOAD" "$GUARD_SO" "$HOOK_SO" "$CARGO" "$PIN"; do
  [ -s "$f" ] || { echo "ERROR: missing or empty $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work/mini_apk"

echo "[1/6] mini apk for manifest rebuild"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], 'w')
for info in zin.infolist():
    name = info.filename
    if name not in ('AndroidManifest.xml', 'resources.arsc', 'classes.dex') and not name.startswith('res/'):
        continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name, date_time=info.date_time)
    zi.compress_type = zipfile.ZIP_STORED if name == 'resources.arsc' else zipfile.ZIP_DEFLATED
    zi.external_attr = info.external_attr
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
bash "$APKTOOL" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding='utf-8')
old_factory = 'androidx.core.app.CoreComponentFactory'
new_factory = 'com.starry.magic.sign.StarryAppComponentFactory'
if ('android:appComponentFactory="%s"' % old_factory) not in t:
    raise SystemExit('official CoreComponentFactory attribute missing')
t = t.replace('android:appComponentFactory="%s"' % old_factory,
              'android:appComponentFactory="%s"' % new_factory, 1)
if 'com.starry.magic.sycs1.Sycs1InitProvider' in t:
    raise SystemExit('Sycs1InitProvider unexpectedly already present')
prov = (
    '\n        <provider\n'
    '            android:name="com.starry.magic.sycs1.Sycs1InitProvider"\n'
    '            android:authorities="%s.starryinit"\n'
    '            android:enabled="true"\n'
    '            android:exported="false"\n'
    '            android:initOrder="100" />\n'
) % pkg
start = t.find('<application')
if start < 0: raise SystemExit('application open tag missing')
end = t.find('>', start)
if end < 0: raise SystemExit('application open tag end missing')
t = t[:end+1] + prov + t[end+1:]
p.write_text(t, encoding='utf-8')
print('  manifest text: provider first child + appComponentFactory replaced')
PY
bash "$APKTOOL" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], 'wb').write(zipfile.ZipFile(sys.argv[1]).read('AndroidManifest.xml'))
PY
"$PY" - "$WORK/work/AndroidManifest.xml" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
assert b[:4] == b'\x03\x00\x08\x00', 'manifest is not binary AXML'
for name in ('com.starry.magic.sign.StarryAppComponentFactory', 'com.starry.magic.sycs1.Sycs1InitProvider',
             'com.aiyue.wscq.starryinit', 'com.unity3d.player.UnityPlayerActivity',
             'com.unity3d.player.PrivacyActivity'):
    assert name.encode('utf-16-le') in b, 'manifest missing ' + name
print('  AXML markers ok (%d B)' % len(b))
PY

echo "[2/6] merge APK"
"$PY" "$SYCS1/scripts/merge_apk_sycs1.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes2 "$BOOT_DEX" --classes3 "$KILLER_DEX" \
  --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/6] zipalign + sign"
rm -f "$UNSIGNED.idsig" "$SIGNED" "$SIGNED.idsig" "$FINAL" "$FINAL.idsig"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/6] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/6] verify"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" | sed -n '1,12p'
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$SYCS1" --game-id sycs1 --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/6] integrity audit"
"$PY" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith('META-INF/')
replaced = {'AndroidManifest.xml'}
added_expected = {'classes2.dex', 'classes3.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced:
        continue
    if zf.read(n) != zb.read(n):
        raise SystemExit('untouched entry changed: ' + n)
    unchanged += 1
zb_names = set(zb.namelist())
zf_names = set(zf.namelist())
extra = {n for n in zf_names - zb_names if not sig(n)}
if extra != added_expected:
    raise SystemExit('unexpected added entries: %r' % sorted(extra))
if {'classes.dex', 'resources.arsc', 'lib/arm64-v8a/libil2cpp.so',
    'assets/bin/Data/Managed/Metadata/global-metadata.dat'} & (extra | replaced):
    raise SystemExit('critical original entry changed')
c2 = zf.read('classes2.dex'); c3 = zf.read('classes3.dex')
for token in (b'Sycs1InitProvider', b'Sycs1PayloadLoader', b'Sycs1Hooks', b'GuardBoot', b'GuardEd25519', b'StarryAppComponentFactory', b'XGYX'):
    if token not in c2: raise SystemExit('classes2 missing ' + token.decode())
for token in (b'KillerApplication193', b'com.aiyue.wscq'):
    if token not in c3: raise SystemExit('classes3 missing ' + token.decode())
for label, blob in (('classes2', c2), ('classes3', c3)):
    for bad in (b'SignSpoof', b'StarryInitProvider', b'libstarry_magic'):
        if bad in blob: raise SystemExit('%s contains forbidden %s' % (label, bad.decode()))
if any(n.endswith('/libstarry_magic.so') for n in zf_names): raise SystemExit('old starry_magic.so present')
print('verify: unchanged=%d; replaced=manifest; added=classes2+classes3+guard.so+pin; c2=%d c3=%d' % (unchanged, len(c2), len(c3)))
PY
echo "[assemble] done → $FINAL"
echo "[assemble] md5=$(md5 -q "$FINAL") sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}') size=$(wc -c < "$FINAL")"
