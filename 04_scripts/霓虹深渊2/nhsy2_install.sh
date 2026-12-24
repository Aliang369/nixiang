#!/usr/bin/env bash
# 霓虹深渊2 vc1042 星光版装机：用户已明确授权本机 emulator-5556 卸载 TapTap 官方包并安装，不备份数据。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="霓虹深渊2"
PKG="com.veewo.neonabyss2"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NIXIANG/08_output/$GAME/${GAME}_2026.12.23_nhsy2-xgyx-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
md5f() { md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ "$SERIAL" = "emulator-5556" ] || { echo "ERROR: unexpected serial $SERIAL" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${NHSY2_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；未获卸载重装确认时拒绝卸载" >&2
    exit 1
  fi
  echo "[install] 用户已确认：卸载本机官方包并安装星光版，不备份应用数据"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK"
adb -s "$SERIAL" shell dumpsys package "$PKG" | grep -E "versionCode=|versionName=" | head -3 || true
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
