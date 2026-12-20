#!/usr/bin/env bash
# 保卫萝卜1 bwlb：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/保卫萝卜1/保卫萝卜1_2.0.19_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/保卫萝卜1/保卫萝卜1_2.0.19_official.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/bwlb/native/BwlbMod.cpp"
BWLB="$NIXIANG/mod-menu/mod-menu-games/bwlb"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 保卫萝卜1 --expect-vn 2.0.19 --expect-vc 74993 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] 禁止复活已删除类"
bash "$NIXIANG/04_scripts/_common/check_deleted_class_injection.sh"
echo "[gate 5/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 保卫萝卜1
echo "[gate 6/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 7/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$BWLB" --game-id bwlb --package com.carrot.carrotfantasy --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 8/8] 结构断言：base 未改条目 + classes4 + manifest"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib
zb, zf = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
for n in ("classes.dex", "classes2.dex", "classes3.dex", "resources.arsc", "lib/arm64-v8a/libgame.so"):
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("changed: " + n)
c4 = zf.read("classes4.dex")
for t in (b"BwlbInitProvider", b"BwlbPayloadLoader", b"BwlbHooks", b"bwlb_app_name"):
    if t not in c4: raise SystemExit("classes4 missing " + t.decode())
print("structure assertions PASS")
PY
echo "[gate] ALL PASS"