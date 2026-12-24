#!/usr/bin/env bash
# 勇士之心 1.0.7 XGYX 装配：薄引导 dex + killer dex + Manifest Provider + 最小 libsecret NOP + 签名 + 插签名块
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YSZX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YSZX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="勇士之心"; VERSION="1.0.7"; PKG="com.fightingstars.games.warrior"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_taptap_official.apk"
EXPECT_BASE_MD5="98327cbeee8d48ef73a6210f2460b11b"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_xgyx-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_xgyx-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/yszx_stage"
SMALI="$NIXIANG/01_tools/smali"; APKTOOL="$NIXIANG/01_tools/apktool/apktool"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$YSZX/build/bootstrap/classes5.dex"
KILLER="$OUT/killer/ysxz_signature_killer.dex"
PAYLOAD="$YSZX/build/payload/menu.apk"; GUARD_SO="$YSZX/build/payload/libstarryguard.so"
CARGO="$YSZX/build/payload/cargo.bin"; PIN="$YSZX/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$KILLER" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN"; do [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
GOT="$(md5 -q "$BASE")"; [ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"; rm -rf "$WORK/work" "$WORK/mini_dec"; mkdir -p "$WORK/work"
echo "[1/7] mini apk for manifest"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ('AndroidManifest.xml','resources.arsc','classes.dex')
zin=zipfile.ZipFile(sys.argv[1]); zout=zipfile.ZipFile(sys.argv[2],'w')
for info in zin.infolist():
    n=info.filename
    if n not in keep and not n.startswith('res/'): continue
    data=zin.read(n); zi=zipfile.ZipInfo(n); zi.compress_type=zipfile.ZIP_STORED if n=='resources.arsc' else zipfile.ZIP_DEFLATED; zout.writestr(zi,data)
zout.close(); zin.close()
PY
bash "$APKTOOL" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys
from pathlib import Path
p=Path(sys.argv[1]); pkg=sys.argv[2]; t=p.read_text(encoding='utf-8')
need='android:name="dev.mars.secure.ProxyApplication"'
if t.count(need)!=1: raise SystemExit('official ProxyApplication count=%d'%t.count(need))
if 'android:appComponentFactory=' in t: raise SystemExit('official manifest unexpectedly has appComponentFactory')
t=t.replace(need, need+'\n        android:appComponentFactory="com.starry.magic.yszx.YszxAppComponentFactory"',1)
if 'com.starry.magic.yszx.YszxInitProvider' not in t:
    prov='''\n        <provider\n            android:name="com.starry.magic.yszx.YszxInitProvider"\n            android:authorities="%s.starryinit"\n            android:enabled="true"\n            android:exported="false"\n            android:initOrder="100" />\n''' % pkg
    t=t.replace('</application>', prov+'\n    </application>',1)
p.write_text(t,encoding='utf-8')
PY
bash "$APKTOOL" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2],'wb').write(zipfile.ZipFile(sys.argv[1]).read('AndroidManifest.xml'))
PY
echo "[1b/7] patch libsecret.so (dirty NOP + force PackageManager signature path)"
"$PY" - "$BASE" "$WORK/work/libsecret.orig.so" <<'PY'
import sys, zipfile
open(sys.argv[2],'wb').write(zipfile.ZipFile(sys.argv[1]).read('lib/arm64-v8a/libsecret.so'))
PY
"$PY" "$NIXIANG/04_scripts/勇士之心/yszx_patch_libsecret.py" "$WORK/work/libsecret.orig.so" "$WORK/work/libsecret.patched.so"
echo "[2/7] merge apk"
"$PY" "$YSZX/scripts/merge_apk_yszx.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" --classes2 "$D8_BOOT" --classes3 "$KILLER" --guard-so "$GUARD_SO" --secret-so "$WORK/work/libsecret.patched.so" --pin "$PIN" --out "$UNSIGNED"
echo "[3/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry --ks-pass pass:starry2026 --key-pass pass:starry2026 --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true --out "$SIGNED" "$WORK/work/aligned.apk"
echo "[4/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"
echo "[5/7] verify signature/xgyx/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" | sed -n '1,12p'
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YSZX" --game-id yszx --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
echo "[6/7] structure assertions"
"$PY" - "$BASE" "$FINAL" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile, hashlib
base,final,mani=sys.argv[1:4]
zb,zf=zipfile.ZipFile(base),zipfile.ZipFile(final)
nb={i.filename for i in zb.infolist()}; nf={i.filename for i in zf.infolist()}
allowed={'AndroidManifest.xml','classes2.dex','classes3.dex','lib/arm64-v8a/libstarryguard.so','lib/arm64-v8a/libsecret.so','assets/starry_guard_pin.json'}
changed=[]; removed=[]
for n in sorted(nb):
    if n not in nf: removed.append(n); continue
    if n in allowed: continue
    if hashlib.sha256(zb.read(n)).digest()!=hashlib.sha256(zf.read(n)).digest(): changed.append(n)
added=sorted(nf-nb)
if changed or removed: raise SystemExit('unexpected changed=%r removed=%r'%(changed,removed))
import re
sig=re.compile(r'^META-INF/(?:MANIFEST\.MF|STARRY\.(?:SF|RSA))$')
unexpected=[n for n in added if n not in allowed and not sig.match(n)]
if unexpected: raise SystemExit('unexpected added=%r'%unexpected)
m=zf.read('AndroidManifest.xml')
mt=m.decode('utf-16le', errors='ignore')
if 'YszxInitProvider' not in mt or 'YszxAppComponentFactory' not in mt: raise SystemExit('manifest markers missing')
c2=zf.read('classes2.dex'); c3=zf.read('classes3.dex')
for tok in (b'YszxInitProvider',b'YszxPayloadLoader',b'YszxHooks',b'YszxAppComponentFactory',b'XGYX'):
    if tok not in c2: raise SystemExit('classes2 missing '+tok.decode())
if b'yszx_early' in c2 or b'YsxzSec' in c2: raise SystemExit('watchdog residue in classes2')
if b'KillerApplication193' not in c3: raise SystemExit('killer missing')
if hashlib.sha256(zb.read('classes.dex')).digest()!=hashlib.sha256(zf.read('classes.dex')).digest(): raise SystemExit('classes.dex must stay official')
sec_b=zb.read('lib/arm64-v8a/libsecret.so'); sec_f=zf.read('lib/arm64-v8a/libsecret.so')
import struct
if len(sec_b)!=len(sec_f): raise SystemExit('libsecret size changed')
d=[i for i in range(len(sec_b)) if sec_b[i]!=sec_f[i]]
if len(d)!=7: raise SystemExit('libsecret patch bytes unexpected: %r'%d)
if struct.unpack_from('<I',sec_f,0x545a0)[0]!=0xD503201F: raise SystemExit('dirty-store NOP missing')
if struct.unpack_from('<I',sec_f,0x47e68)[0]!=0x14000038: raise SystemExit('PM-signature-path branch missing')
if struct.unpack_from('<I',sec_f,0x3ed0c)[0]!=0xB90F0109: raise SystemExit('0x3ed0c store must stay intact (self-check-ran flag)')
print('verify: official entries untouched; added=%s' % added)
PY
echo "[7/7] done"
echo "[assemble] final=$FINAL"
echo "[assemble] md5=$(md5 -q "$FINAL") sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}') size=$(wc -c < "$FINAL")"
