#!/usr/bin/env bash
# 迷雾大陆新菜单 mwdl：装机前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/迷雾大陆/迷雾大陆_16.0.0_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/迷雾大陆/迷雾大陆_16.0.0_taptap_official.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/mwdl/native/MwdlMod.cpp"
MWDL="$NIXIANG/mod-menu/mod-menu-games/mwdl"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done

echo "[gate 1/7] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 迷雾大陆 --expect-vn 16.0.0 --expect-vc 21 --require-aapt2
echo "[gate 2/7] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/7] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/7] 禁止复活已删除类"
bash "$NIXIANG/04_scripts/_common/check_deleted_class_injection.sh"
echo "[gate 5/7] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 迷雾大陆
echo "[gate 6/7] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 7/7] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$MWDL" --game-id mwdl --package com.hortor.mwdl --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 8/8] 注入 JS 反射契约：dex 内必须有 public static get_ret(I)Z / get_val(I)F"
C5_CHECK="$NIXIANG/13_scratch/mwdl_gate_c5"
rm -rf "$C5_CHECK"; mkdir -p "$C5_CHECK"
"$NIXIANG_PYTHON" - "$APK" "$C5_CHECK/classes5.dex" <<'PYC5'
import sys, zipfile
open(sys.argv[2], 'wb').write(zipfile.ZipFile(sys.argv[1]).read('classes5.dex'))
PYC5
bash "$NIXIANG/01_tools/smali/baksmali" d -o "$C5_CHECK/smali" "$C5_CHECK/classes5.dex" >/dev/null
C5_SMALI="$C5_CHECK/smali/com/starry/magic/mwdl/MwdlHooks.smali"
[ -f "$C5_SMALI" ] || { echo "  FAIL MwdlHooks.smali 缺失" >&2; exit 1; }
grep -qx '\.method public static get_ret(I)Z' "$C5_SMALI" || { echo "  FAIL 缺 get_ret(I)Z（JS 反射名不匹配）" >&2; exit 1; }
grep -qx '\.method public static get_val(I)F' "$C5_SMALI" || { echo "  FAIL 缺 get_val(I)F（JS 反射名不匹配）" >&2; exit 1; }
echo "  MwdlHooks 反射方法契约 PASS"
echo "[gate] ALL PASS"
