#!/usr/bin/env bash
# 保卫萝卜2 bwlb2 星光版装机：覆盖失败且用户已授权异签名卸载时，走卸载重装（不备份）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="保卫萝卜2"
VERSION="5.2.8"
PKG="com.carrot.iceworld"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.bwlb2_install_ok"
md5f() { md5 -q "$1" 2>/dev/null || md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing $SERIAL_FILE" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ -n "$SERIAL" ] || { echo 'ERROR: empty serial' >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK"; then
  if [ "${BWLB2_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo 'ERROR: 覆盖安装失败（签名冲突）；用户已授权卸载重装时请设 BWLB2_ALLOW_UNINSTALL=1' >&2
    exit 1
  fi
  echo '[install] 用户已授权：卸载原版并安装星光版（不做数据备份）'
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"