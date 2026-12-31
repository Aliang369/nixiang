#!/usr/bin/env bash
# 苍翼：混沌效应 交付前静态门禁。
# 说明：本作官方包带 TapTap SDK，但本轮范围不含 TapTap 登录/验签落地，官方 TapTap 链路 dex 原样保留；
# 按 pre_install_gate 的显式逃生门 TAP_MODE_CHECK=0 跳过该专项检查，并在装机报告记录理由。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="苍翼：混沌效应"
PKG="com.actgames.bbee"
BASE="$NIXIANG/02_apks/$GAME/base.apk"
APK="$NIXIANG/08_output/$GAME/${GAME}_1.1.8_cyhdxy-releaseSigned.apk"
CYHDXY="$NIXIANG/mod-menu/mod-menu-games/cyhdxy"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
echo "[static] pre_install_gate (TAP_MODE_CHECK=0: 本轮不做 TapTap 登录/验签落地)"
TAP_MODE_CHECK=0 bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --apk "$APK" --base-apk "$BASE" \
  --menu-dex "$APK" --menu-dex-name classes4.dex \
  --needle 'CyhdxyInitProvider' --needle 'CyhdxyPayloadLoader' --needle 'CyhdxyHooks' --needle 'libcyhdxy_hook.so'
echo "[static] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CYHDXY/native/CyhdxyMod.cpp"
echo "[static] Guard release verify"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$CYHDXY" --game-id cyhdxy --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
echo "[static] XGYX verify"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX
echo "[static] all gates passed"