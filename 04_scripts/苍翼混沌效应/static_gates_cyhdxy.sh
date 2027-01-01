#!/usr/bin/env bash
# 苍翼：混沌效应 交付前静态门禁。
# TapTap 网页登录：classes3.dex 已按官方证书 MD5 + fallbackToWeb 静态改包，查12 正常通过。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="苍翼：混沌效应"
PKG="com.actgames.bbee"
BASE="$NIXIANG/02_apks/苍翼：混沌效应_1.1.8（官方原版包）.apk"
APK="$NIXIANG/08_output/$GAME/${GAME}_1.1.8_cyhdxy-releaseSigned.apk"
CYHDXY="$NIXIANG/mod-menu/mod-menu-games/cyhdxy"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
echo "[static] pre_install_gate (TapTap web-login patch included)"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --apk "$APK" --base-apk "$BASE" \
  --menu-dex "$APK" --menu-dex-name classes4.dex \
  --needle 'CyhdxyInitProvider' --needle 'CyhdxyPayloadLoader' --needle 'CyhdxyHooks' --needle 'libcyhdxy_hook.so' \
  --needle '40dfccc896a02ab8c5a8446a0ad82843'
echo "[static] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CYHDXY/native/CyhdxyMod.cpp"
echo "[static] Guard release verify"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$CYHDXY" --game-id cyhdxy --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
echo "[static] XGYX verify"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX
echo "[static] all gates passed"
