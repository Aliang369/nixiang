#!/usr/bin/env bash
# 绿梦 1.2.4 星光版 lmskzs 装机：默认覆盖；异签名且用户已明确授权时 LMSKZS_ALLOW_UNINSTALL=1 卸载重装（清应用数据，不备份）。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="绿梦"
VERSION="1.2.4"
PKG="com.zhuziplay.lvmengnew.op"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_lmskzs-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
md5f() { md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ "$SERIAL" = "emulator-5558" ] || { echo "ERROR: unexpected serial $SERIAL" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${LMSKZS_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；未获卸载重装确认时拒绝卸载" >&2
    exit 1
  fi
  echo "[install] 用户已明确授权卸载官方原版并安装星光版（清应用数据，不备份）"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
