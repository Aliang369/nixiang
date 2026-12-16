#!/usr/bin/env bash
# 蓝本：04_scripts/弓箭传说2/gjc2_install.sh；本文件只做平台适配，复用统一入口
# 04_scripts/_common/install_starry_apk.sh（异签卸载需 GJC2_ALLOW_UNINSTALL=1 明确授权）。
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/gjc2_win_common.sh"

SIGNED="$OUT_DIR/${GAME}_${VERSION}_surgical-releaseSigned.apk"
STATE_FILE="$HERE/.device_serial"
OK_STAMP="$HERE/.install_ok"
SERIAL="${GJC2_SERIAL:-emulator-5554}"
if [ -f "$STATE_FILE" ]; then
  ST="$(tr -d "[:space:]" < "$STATE_FILE")"
  [ -z "$SERIAL" ] && SERIAL="$ST"
fi

[ -f "$SIGNED" ] || { echo "ERROR: 缺少签名包 ${SIGNED}（先跑 sign 阶段）" >&2; exit 1; }
"${ADB_BIN:-adb}" -s "$SERIAL" get-state >/dev/null 2>&1 || { echo "ERROR: 设备 $SERIAL 不在线" >&2; exit 1; }

ARGS=( --apk "$(winpath "$SIGNED")" --pkg "$PKG" --serial "$SERIAL" --so-tag "[Gjc2]" --game-id "gjc2" )
if [ "${GJC2_ALLOW_UNINSTALL:-0}" = "1" ]; then
  ARGS+=( --clean )
fi
if [ "${GJC2_NO_RESERVE:-0}" = "1" ]; then
  ARGS+=( --no-reserve )
fi
bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" ${ARGS[@]+"${ARGS[@]}"}

{
  echo "installed_at=$(date "+%Y-%m-%d %H:%M:%S")"
  echo "serial=$SERIAL"
  echo "apk=$SIGNED"
  echo "apk_md5=$(md5f "$SIGNED")"
} > "$OK_STAMP"
echo "[install] done → $PKG on $SERIAL"
