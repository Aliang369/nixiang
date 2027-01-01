#!/usr/bin/env bash
# 霓虹深渊2：装机后 L2 机器预检（post_install_precheck.sh，绑定目标 serial_file 与安装回执 .install_ok）。
# 只做装机层运行时证据与空转稳定性；不点击界面、不替代用户 L3 功能实测；证据落 13_scratch/nhsy2/precheck。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
INSTALL_STAMP="$SCRIPT_DIR/.install_ok"
MARKERS="$NIXIANG/10_docs/霓虹深渊2/预检标记.txt"
PKG="com.veewo.neonabyss2"
RESULT_DIR="$NIXIANG/13_scratch/nhsy2/precheck"
RESULT_FILE="$RESULT_DIR/precheck_latest.json"
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
mkdir -p "$RESULT_DIR"
[ -f "$INSTALL_STAMP" ] || { echo "ERROR: 缺少安装回执 $INSTALL_STAMP" >&2; exit 1; }
bash "$NIXIANG/04_scripts/_common/post_install_precheck.sh" \
  --game "霓虹深渊2" \
  --serial "$SERIAL" \
  --serial-file "$SERIAL_FILE" \
  --install-stamp "$INSTALL_STAMP" \
  --pkg "$PKG" \
  --markers "$MARKERS" \
  --result-file "$RESULT_FILE" \
  --idle-min 3 --launch-timeout 120 --auth-timeout 300
