#!/usr/bin/env bash
# 植物大战僵尸2 星光版装机：默认覆盖安装；异签名且用户已授权时 ZWDZJS2_ALLOW_UNINSTALL=1 走卸载重装（不备份）。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="植物大战僵尸2"
VERSION="4.3.42"
PKG="com.popcap.pvz2cthdbk"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_zwdzjs2-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
md5f() { md5 -q "$1" 2>/dev/null || md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}（先跑 device_ready_zwdzjs2.sh）" >&2; exit 1; }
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
  if [ "${ZWDZJS2_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；用户已授权卸载重装时请设 ZWDZJS2_ALLOW_UNINSTALL=1" >&2
    exit 1
  fi
  echo "[install] 已授权卸载原版并重装（不备份数据）"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
