#!/usr/bin/env bash
# 霓虹深渊2（定制）nhsy2-dz：装机后 L2 机器预检（post_install_precheck.sh，绑定雷电-2 serial 与 dz 专属安装回执）。
# 只做装机层运行时证据与空转稳定性；不点击界面、不替代用户 L3 功能实测；证据落 13_scratch/nhsy2dz/precheck。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
NHSY2DZ="$NIXIANG/mod-menu/mod-menu-games/nhsy2-dz"
source "$NIXIANG/04_scripts/_common/env.sh"
source "$NHSY2DZ/scripts/nhsy2dz_meta.sh"
nhsy2dz_sync_version_meta "$NIXIANG/04_scripts/霓虹深渊2/official_apk.json"
STATE_DIR="$NIXIANG/13_scratch/nhsy2dz"
SERIAL_FILE="$STATE_DIR/.device_serial_dz"
INSTALL_STAMP="$STATE_DIR/.install_ok_dz"
MARKERS="$NIXIANG/10_docs/霓虹深渊2/定制/预检标记_dz.txt"
PKG="$NHSY2DZ_PKG"
RESULT_DIR="$STATE_DIR/precheck"
RESULT_FILE="$RESULT_DIR/precheck_latest.json"
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
mkdir -p "$RESULT_DIR"
[ -f "$INSTALL_STAMP" ] || { echo "ERROR: 缺少安装回执 $INSTALL_STAMP" >&2; exit 1; }
[ "$SERIAL" = "$NHSY2DZ_SERIAL" ] || { echo "ERROR: serial 文件 $SERIAL 与元数据 $NHSY2DZ_SERIAL 不一致" >&2; exit 1; }
bash "$NIXIANG/04_scripts/_common/post_install_precheck.sh" \
  --game "霓虹深渊2" \
  --serial "$SERIAL" \
  --serial-file "$SERIAL_FILE" \
  --install-stamp "$INSTALL_STAMP" \
  --pkg "$PKG" \
  --markers "$MARKERS" \
  --result-file "$RESULT_FILE" \
  --idle-min 3 --launch-timeout 120 --auth-timeout 300
