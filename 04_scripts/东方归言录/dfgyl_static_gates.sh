#!/usr/bin/env bash
# 东方归言录 dfgyl：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="东方归言录"
APK="$NIXIANG/08_output/$GAME/${GAME}_6.6.0_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_6.6.0_官方原版.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/dfgyl/native/DfgylMod.cpp"
DFGYL="$NIXIANG/mod-menu/mod-menu-games/dfgyl"
HOOK="$DFGYL/build/payload/libdfgyl_hook.so"
for f in "$APK" "$BASE" "$CPP" "$HOOK"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/7] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game "$GAME" --expect-vn 6.6.0 --expect-vc 92 --require-aapt2
echo "[gate 2/7] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/7] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/7] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game "$GAME"
echo "[gate 5/7] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 23 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 6/7] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$DFGYL" --game-id dfgyl --package com.gg.touhoulw --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/7] 结构断言"
"$NIXIANG_PYTHON" - "$BASE" "$APK" "$HOOK" "$DFGYL/build/bootstrap/classes2.dex" "$DFGYL/build/signature/classes.dex" <<'PY'
import sys, zipfile, hashlib
base, final, hook, dex_boot, patched_dex = sys.argv[1:6]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n in ('AndroidManifest.xml', 'classes.dex') or n.startswith('META-INF/'): continue
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('changed original entry: ' + n)
if zf.read('classes2.dex') != open(dex_boot, 'rb').read(): raise SystemExit('classes2.dex differs')
if zf.read('classes.dex') != open(patched_dex, 'rb').read(): raise SystemExit('classes.dex differs')
c2 = zf.read('classes2.dex'); c1 = zf.read('classes.dex'); h = open(hook, 'rb').read()
if b'84:F8:B9:6B:4A:53:E9:88:0B:14:B8:0B:AF:80:FB:6A' not in c1: raise SystemExit('official MD5 missing')
for t in (b'DfgylInitProvider', b'DfgylPayloadLoader', b'DfgylHooks', b'DfgylResourceContext'):
    if t not in c2: raise SystemExit('classes2 missing ' + t.decode())
for t in (b'[Dfgyl]', b'Java_com_starry_magic_dfgyl_DfgylHooks_nativeSync'):
    if t not in h: raise SystemExit('hook missing ' + t.decode())
for bad in (b'ArsbdInitProvider', b'ArsbdPayloadLoader', b'ArsbdHooks', b'StarryInitProvider', b'libwbmod.so', b'libmsy-sdk.so', b'libtoolChecker.so'):
    if bad in zf.read('classes2.dex') or bad in h or bad in zf.namelist(): raise SystemExit('stale marker ' + bad.decode())
lib = zf.read('lib/arm64-v8a/libil2cpp.so')
if hashlib.sha256(lib).hexdigest() != '57d1764d5b27ea8208331374a85bec44395cf23f3cfcefb4e70001c7e98c7aab': raise SystemExit('libil2cpp changed')
print('structure assertions PASS; hook_sha256=' + hashlib.sha256(h).hexdigest()[:16])
PY
echo "[gate] ALL PASS"