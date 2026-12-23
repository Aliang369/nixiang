#!/usr/bin/env bash
# 生存33天 XGYX 装机：用户已明确授权卸载原版、不备份任何数据；优先尝试同签名覆盖。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="生存33天"
VERSION="1.0.26"
PKG="com.lgcb.scsst.sc33ttaptapwz37zgx3.dayssurvive"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
md5f() { md5 -q "$1" 2>/dev/null || md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}（先跑 device_ready_sc33.sh）" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ -n "$SERIAL" ] || { echo "ERROR: empty serial" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${SC33_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；用户已授权卸载重装时请设 SC33_ALLOW_UNINSTALL=1" >&2
    exit 1
  fi
  echo "[install] 用户已授权卸载原版重装，不备份任何数据"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
