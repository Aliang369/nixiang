#!/usr/bin/env bash
# 阿瑞斯病毒 arsbd：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="阿瑞斯病毒"
APK="$NIXIANG/08_output/$GAME/${GAME}_2.0.0_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_2.0.0_official.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/arsbd/native/ArsbdMod.cpp"
ARSBD="$NIXIANG/mod-menu/mod-menu-games/arsbd"
HOOK="$ARSBD/build/payload/libarsbd_hook.so"
TAP_DEX="$ARSBD/build/tapdex/classes3.dex"
for f in "$APK" "$BASE" "$CPP" "$HOOK" "$TAP_DEX"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/7] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game "$GAME" --expect-vn 2.0.0 --expect-vc 50 --require-aapt2
echo "[gate 2/7] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/7] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/7] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game "$GAME"
echo "[gate 5/7] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 6/7] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$ARSBD" --game-id arsbd --package com.zzonegame.aresvirus --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/7] 结构断言：base 未改条目 + classes5 + manifest + hook 字节"
"$NIXIANG_PYTHON" - "$BASE" "$APK" "$HOOK" "$TAP_DEX" <<'PY'
import sys, zipfile, hashlib
base, final, hook, tap_dex = sys.argv[1:5]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n in ('AndroidManifest.xml', 'classes3.dex') or n.startswith('META-INF/'):
        continue
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit('changed original entry: ' + n)
c5 = zf.read('classes5.dex')
tap = zf.read('classes3.dex')
if tap != open(tap_dex, 'rb').read(): raise SystemExit('classes3.dex differs from patched tapdex')
if b'e85e45f3f5c4798963e0cbf66392246f' not in tap: raise SystemExit('tapdex missing official cert MD5')
for marker in (b'Lcom/taptap/sdk/kit/internal/utils/TapSignKit;', b'Lcom/taptap/sdk/login/impl/utils/ClientLoginUtils;', b'Lcom/taptap/sdk/initializer/repository/GatekeeperRepository;'):
    if marker not in tap: raise SystemExit('tapdex missing marker ' + marker.decode())
for t in (b'ArsbdInitProvider', b'ArsbdPayloadLoader', b'ArsbdHooks', b'ArsbdResourceContext'):
    if t not in c5: raise SystemExit('classes5 missing ' + t.decode())
for bad in (b'BwlbInitProvider', b'BwlbPayloadLoader', b'BwlbHooks', b'StarryInitProvider'):
    if bad in c5: raise SystemExit('classes5 stale marker ' + bad.decode())
h = open(hook, 'rb').read()
for t in (b'[Arsbd]', b'Java_com_starry_magic_arsbd_ArsbdHooks_nativeSync', bytes.fromhex('43436861726163746572'), bytes.fromhex('434669676874506172745f4d6f6e73746572')):
    if t not in h: raise SystemExit('hook missing expected bytes: ' + t.hex())
for bad in (b'bwlb', b'Bwlb', b'carrot', b'Carrot'):
    if bad in h: raise SystemExit('hook contains stale marker ' + bad.decode())
lib = zf.read('lib/arm64-v8a/libil2cpp.so')
if hashlib.sha256(lib).hexdigest() != 'b98dbf825a9c1015e532e43dbf8463f0a8951e661d5fcac304c420bd32c04ec8':
    raise SystemExit('libil2cpp changed')
print('structure assertions PASS; hook_sha256=' + hashlib.sha256(h).hexdigest()[:16])
PY
echo "[gate] ALL PASS"
