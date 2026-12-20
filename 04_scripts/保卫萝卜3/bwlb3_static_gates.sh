#!/usr/bin/env bash
# 保卫萝卜3 bwlb3：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/保卫萝卜3/保卫萝卜3_6.4.1_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/保卫萝卜3/保卫萝卜3_6.4.1_official_4399.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/bwlb3/native/Bwlb3Mod.cpp"
BWLB3="$NIXIANG/mod-menu/mod-menu-games/bwlb3"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 保卫萝卜3 --expect-vn 6.4.1 --expect-vc 9251 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] 禁止复活已删除类"
bash "$NIXIANG/04_scripts/_common/check_deleted_class_injection.sh"
echo "[gate 5/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 保卫萝卜3
echo "[gate 6/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 7/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$BWLB3" --game-id bwlb3 --package com.feiyu.carrot3.m4399 --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 8/8] 结构断言：base 未改条目 + classes8 + manifest"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib
zb, zf = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
zf_names = set(zf.namelist())
for info in zb.infolist():
    n = info.filename
    if n == 'AndroidManifest.xml' or n.startswith('META-INF/'):
        continue
    if n not in zf_names: raise SystemExit('missing entry: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('changed: ' + n)
c7 = zf.read('classes8.dex')
for t in (b'Bwlb3InitProvider', b'Bwlb3PayloadLoader', b'Bwlb3Hooks', b'bwlb3_app_name'):
    if t not in c7: raise SystemExit('classes8.dex missing ' + t.decode())
if b'SignSpoof' in c7 or b'StarryInitProvider' in c7: raise SystemExit('legacy marker in classes8.dex')
lib = zf.read('lib/arm64-v8a/libgame.so')
if hashlib.sha256(lib).hexdigest() != 'a216380d9d146b5dac7ab0d4752fbb882cd3687d99b44cd9ac1a77dd89e31325': raise SystemExit('libgame.so sha256 mismatch')
print('structure assertions PASS: all untouched entries identical, classes8 markers ok, libgame sha256 ok')
PY
echo "[gate] ALL PASS"
