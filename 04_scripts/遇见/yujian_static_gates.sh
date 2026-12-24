#!/usr/bin/env bash
# 遇见 yujian：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/遇见/遇见_2.0.3.0_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/遇见/遇见_2.0.3.0_official.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/yujian/native/YujianMod.cpp"
YJ="$NIXIANG/mod-menu/mod-menu-games/yujian"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 遇见 --expect-vn 2.0.3.0 --expect-vc 2030 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 遇见
echo "[gate 5/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 6/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$YJ" --game-id yujian --package com.kqengine.meet --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/8] 结构断言：官方条目未改 + classes3 + manifest"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib
zb, zf = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
zf_names = set(zf.namelist())
for info in zb.infolist():
    n = info.filename
    if n == 'AndroidManifest.xml' or n == 'classes.dex' or n.startswith('META-INF/'):
        continue
    if n not in zf_names: raise SystemExit('missing entry: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('changed: ' + n)
c1 = zf.read('classes.dex')
if b'197abe332aa706d62ad70f6215cf1c4d' not in c1: raise SystemExit('TapSignKit official MD5 missing')
if b'com.BG.sdk.action' not in c1 or b'com.taptap.sdk.action' in c1: raise SystemExit('TapTap web-login action patch missing')
c3 = zf.read('classes3.dex')
for t in (b'YujianInitProvider', b'YujianPayloadLoader', b'YujianHooks', b'yujian_app_name'):
    if t not in c3: raise SystemExit('classes3.dex missing ' + t.decode())
if b'OriginalSignatureApp' in c3 or b'libwbmod' in c3 or b'StarryInitProvider' in c3: raise SystemExit('forbidden shell marker in classes3.dex')
lib = zf.read('lib/arm64-v8a/libClient.so')
if hashlib.sha256(lib).hexdigest() != '1114643ad5ad730ea37b886995a1ed00dc599e0096b492c7138babb5451666d1': raise SystemExit('libClient.so sha256 mismatch')
# hook so is inside XGYX cargo/menu payload, validated by guard_build.py verify above.
print('structure assertions PASS: untouched entries identical, classes3 markers ok, libClient sha256 ok')
PY
echo "[gate 8/8] 私有工程隔离：共享模板/公共 Guard/其他游戏目录未改"
git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-ui mod-menu/menu-model mod-menu/bootstrap-shared mod-menu/guard mod-menu/tools mod-menu/mod-menu-games/bwlb4 mod-menu/mod-menu-games/yimo || { echo "ERROR: shared template/Guard/other game changed" >&2; exit 1; }
echo "  shared template untouched"
echo "[gate] ALL PASS"
