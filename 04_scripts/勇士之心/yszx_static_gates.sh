#!/usr/bin/env bash
# 勇士之心 yszx 1.0.7 装机前机器门禁（只校验，不改 APK）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="勇士之心"; APK="$NIXIANG/08_output/$GAME/${GAME}_1.0.7_xgyx-releaseSigned.apk"; BASE="$NIXIANG/02_apks/$GAME/${GAME}_1.0.7_taptap_official.apk"
YSZX="$NIXIANG/mod-menu/mod-menu-games/yszx"; CPP="$YSZX/native/YszxMod.cpp"; HOOK="$YSZX/build/payload/libyszx_hook.so"
for f in "$APK" "$BASE" "$CPP" "$HOOK"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/7] check_release_apk"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game "$GAME" --expect-vn 1.0.7 --expect-vc 8 --require-aapt2
echo "[gate 2/7] check_release_code_clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/7] check_framework_isolation"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/7] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game "$GAME"
echo "[gate 5/7] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null && echo '  zipalign 4 PASS'
"$NIXIANG_APKSIGNER" verify --min-sdk-version 24 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 6/7] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$YSZX" --game-id yszx --package com.fightingstars.games.warrior --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/7] structure assertions"
"$NIXIANG_PYTHON" - "$BASE" "$APK" "$HOOK" <<'PY'
import sys, zipfile, hashlib, re, struct
base, final, hook = sys.argv[1:4]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
allowed = {'AndroidManifest.xml','classes2.dex','classes3.dex','lib/arm64-v8a/libstarryguard.so','lib/arm64-v8a/libsecret.so','assets/starry_guard_pin.json'}
sig = re.compile(r'^META-INF/(?:MANIFEST\.MF|STARRY\.(?:SF|RSA))$')
for info in zb.infolist():
    n = info.filename
    if n in allowed or sig.match(n): continue
    if n not in zf.namelist(): raise SystemExit('missing original entry: '+n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('changed original entry: '+n)
extra = [n for n in zf.namelist() if n not in zb.namelist() and n not in allowed and not sig.match(n)]
if extra: raise SystemExit('unexpected extra entries: %r'%extra)
if any('yszx_early' in n for n in zf.namelist()): raise SystemExit('early watchdog so must not be packaged')
if hashlib.sha256(zb.read('classes.dex')).digest() != hashlib.sha256(zf.read('classes.dex')).digest(): raise SystemExit('classes.dex must stay official (no exitProcess patch)')
sb, sf = zb.read('lib/arm64-v8a/libsecret.so'), zf.read('lib/arm64-v8a/libsecret.so')
if len(sb) != len(sf): raise SystemExit('libsecret size changed')
diff = [i for i in range(len(sb)) if sb[i] != sf[i]]
if len(diff) != 7: raise SystemExit('libsecret diff bytes unexpected: %r'%diff)
if struct.unpack_from('<I',sf,0x545a0)[0] != 0xD503201F: raise SystemExit('dirty-store NOP missing')
if struct.unpack_from('<I',sf,0x47e68)[0] != 0x14000038: raise SystemExit('PM signature path branch missing')
if struct.unpack_from('<I',sf,0x3ed0c)[0] != 0xB90F0109: raise SystemExit('0x3ed0c store must stay intact')
c2 = zf.read('classes2.dex'); c3 = zf.read('classes3.dex')
for t in (b'YszxInitProvider', b'YszxPayloadLoader', b'YszxHooks', b'YszxAppComponentFactory', b'XGYX', b'GuardBoot'):
    if t not in c2: raise SystemExit('classes2 missing '+t.decode())
if b'yszx_early' in c2 or b'YsxzSec' in c2: raise SystemExit('watchdog residue in classes2')
for t in (b'KillerApplication193', b'KillerApplication193$l'):
    if t not in c3: raise SystemExit('classes3 missing '+t.decode())
m = zf.read('AndroidManifest.xml').decode('utf-16le', errors='ignore')
if 'YszxInitProvider' not in m: raise SystemExit('manifest missing YszxInitProvider')
if 'YszxAppComponentFactory' not in m: raise SystemExit('manifest missing YszxAppComponentFactory')
h = open(hook,'rb').read()
for t in (b'[Yszx]', b'Java_com_starry_magic_yszx_YszxHooks_nativeSync'):
    if t not in h: raise SystemExit('hook missing marker '+t.decode())
for bad in (b'Gyzw', b'gyzw', b'GyzwHooks'):
    if bad in h: raise SystemExit('hook contains stale gyzw marker '+bad.decode())
print('structure assertions PASS; hook_sha256='+hashlib.sha256(h).hexdigest()[:16])
PY
echo "[gate] ALL PASS"