#!/usr/bin/env bash
# 异环 1.6.0 yh：装机前/交付前机器门禁汇总（只校验，不改 APK；ACE 零新增条目形态）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/异环/异环_1.6.0_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/异环/异环_1.6.0_official.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/yh/native/YhMod.cpp"
YH="$NIXIANG/mod-menu/mod-menu-games/yh"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 异环 --expect-vn 1.6.0 --expect-vc 160 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] pre_install_gate"
# TapTap 改包法已落地在 classes5.dex（TapSignKit.getSign 官方证书 MD5 + LoginTypes WEB），严格门禁放行。
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 异环
echo "[gate 5/8] apksigner v2/v3（v1 关闭，官方无 v1 条目）"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 24 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n "1,12p"
echo "[gate 6/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$YH" --game-id yh --package com.hottagames.yh.laohu --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/8] XGYX cargo verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX
echo "[gate 8/8] ACE 布局指纹（官方 1720 条目零增删；仅 classes3.dex + classes5.dex 等长覆盖）"
"$NIXIANG_PYTHON" "$YH/scripts/yh_layout_check.py" --base "$BASE" --out "$APK" --changed classes3.dex,classes5.dex
echo "[gate] ALL PASS"
