#!/usr/bin/env bash
# 迷雾大陆 16.0.0 新菜单 XGYX 装配：classes4 TapTap Web 登录门控 + classes5 引导 + classes6 签名轨 + Provider/Factory + Guard 资产 + 签名 + XGYX。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MWDL="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MWDL/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="迷雾大陆"
VERSION="16.0.0"
PKG="com.hortor.mwdl"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_16.0.0_taptap_official.apk"
EXPECT_BASE_MD5="e9476890f7d6ef1b6f60eec7e8bd5093"
META="$NIXIANG/04_scripts/$GAME/official_apk.json"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_xgyx-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_xgyx-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/mwdl_stage"
SMALI="$NIXIANG/01_tools/smali"
APKTOOL="$NIXIANG/01_tools/apktool/apktool"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$MWDL/build/bootstrap/classes5.dex"
KILLER_DEX="$MWDL/build/bootstrap/classes6.dex"
PAYLOAD="$MWDL/build/payload/menu.apk"
GUARD_SO="$MWDL/build/payload/libstarryguard.so"
HOOK_SO="$MWDL/build/payload/libmwdl_hook.so"
CARGO="$MWDL/build/payload/cargo.bin"
PIN="$MWDL/build/payload/starry_guard_pin.json"
for f in "$BASE" "$META" "$D8_BOOT" "$KILLER_DEX" "$PAYLOAD" "$GUARD_SO" "$HOOK_SO" "$CARGO" "$PIN"; do
  [ -s "$f" ] || { echo "ERROR: missing or empty $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work/dex" "$WORK/work/smali_c4"

echo "[1/7] extract classes4"
"$PY" - "$BASE" "$META" "$WORK/work/dex" <<'PY'
import hashlib, json, os, sys, zipfile
base, meta, out = sys.argv[1:4]
d = json.load(open(meta, encoding='utf-8'))
raw = open(base, 'rb').read()
assert hashlib.md5(raw).hexdigest() == d['md5'] == 'e9476890f7d6ef1b6f60eec7e8bd5093'
assert d.get('cert_baseline_ok') is True and d.get('no_starry_lib') is True
assert d.get('version_name') == '16.0.0' and d.get('version_code') == 21
z = zipfile.ZipFile(base)
open(os.path.join(out, 'classes4.dex'), 'wb').write(z.read('classes4.dex'))
print('  base identity ok md5=' + d['md5'])
PY

echo "[2/7] classes4: TapTap WebLogin patch"
bash "$SMALI/baksmali" d -o "$WORK/work/smali_c4" "$WORK/work/dex/classes4.dex" >/dev/null
"$PY" "$MWDL/scripts/patch_smali_mwdl.py" "$WORK/work/smali_c4"
bash "$SMALI/smali" assemble -o "$WORK/work/classes4.patched.dex" "$WORK/work/smali_c4" >/dev/null
bash "$SMALI/baksmali" list classes "$WORK/work/dex/classes4.dex" | sort > "$WORK/work/c4_old.txt"
bash "$SMALI/baksmali" list classes "$WORK/work/classes4.patched.dex" | sort > "$WORK/work/c4_new.txt"
diff -q "$WORK/work/c4_old.txt" "$WORK/work/c4_new.txt" >/dev/null || { echo "ERROR: classes4 class set changed" >&2; exit 1; }

echo "[3/7] Manifest: add mwdl InitProvider + StarryAppComponentFactory"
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
if 'com.hortorgames.gamesdk.GameApplication' not in t:
    raise SystemExit('official GameApplication missing in manifest')
old_factory = 'androidx.core.app.CoreComponentFactory'
new_factory = 'com.starry.magic.sign.StarryAppComponentFactory'
if ('android:appComponentFactory="%s"' % old_factory) not in t:
    raise SystemExit('official CoreComponentFactory attribute missing')
t = t.replace('android:appComponentFactory="%s"' % old_factory,
              'android:appComponentFactory="%s"' % new_factory, 1)
if 'com.starry.magic.mwdl.MwdlInitProvider' in t:
    raise SystemExit('MwdlInitProvider unexpectedly already present')
prov = (
    '\n        <provider\n'
    '            android:name="com.starry.magic.mwdl.MwdlInitProvider"\n'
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
for name in ('com.starry.magic.sign.StarryAppComponentFactory', 'com.starry.magic.mwdl.MwdlInitProvider',
             'com.hortorgames.gamesdk.GameApplication', 'com.hortor.mwdl.starryinit'):
    assert name.encode('utf-16-le') in b, 'manifest missing ' + name
print('  AXML markers ok (%d B)' % len(b))
PY

echo "[4/7] merge APK"
"$PY" "$MWDL/scripts/merge_apk_mwdl.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes4 "$WORK/work/classes4.patched.dex" --classes5 "$D8_BOOT" --classes6 "$KILLER_DEX" \
  --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"
echo "[5/7] zipalign + sign"
rm -f "$UNSIGNED.idsig" "$SIGNED" "$SIGNED.idsig" "$FINAL" "$FINAL.idsig"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"
echo "[6/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"
echo "[7/7] verify"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" | sed -n '1,12p'
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$MWDL" --game-id mwdl --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
"$PY" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile, hashlib
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith('META-INF/')
replaced = {'AndroidManifest.xml', 'classes4.dex'}
added_expected = {'classes5.dex', 'classes6.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'}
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
if {'classes.dex','classes2.dex','classes3.dex','resources.arsc','lib/arm64-v8a/libcocos2djs.so'} & (extra | replaced):
    raise SystemExit('critical original entry changed')
c4 = zf.read('classes4.dex'); c5 = zf.read('classes5.dex'); c6 = zf.read('classes6.dex')
if b'starry_force_web_login' not in c4: raise SystemExit('classes4 WebLogin patch missing')
for token in (b'MwdlInitProvider', b'MwdlPayloadLoader', b'MwdlHooks', b'GuardBoot', b'GuardEd25519', b'StarryAppComponentFactory', b'XGYX'):
    if token not in c5: raise SystemExit('classes5 missing ' + token.decode())
for token in (b'KillerApplication193', b'com.hortor.mwdl'):
    if token not in c6: raise SystemExit('classes6 missing ' + token.decode())
for label, blob in (('classes4', c4), ('classes5', c5), ('classes6', c6)):
    for bad in (b'SignSpoof', b'StarryInitProvider', b'libstarry_magic'):
        if bad in blob: raise SystemExit('%s contains forbidden %s' % (label, bad.decode()))
if any(n.endswith('/libstarry_magic.so') for n in zf_names): raise SystemExit('old starry_magic.so present')
print('verify: unchanged=%d; replaced=manifest+classes4; added=classes5+classes6+guard.so+pin; c4=%d c5=%d c6=%d' % (unchanged, len(c4), len(c5), len(c6)))
PY
echo "[assemble] done → $FINAL"
echo "[assemble] md5=$(md5 -q "$FINAL") sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}') size=$(wc -c < "$FINAL")"
