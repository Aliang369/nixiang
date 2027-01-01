#!/usr/bin/env bash
# 遇见 2.0.3.0 装机：仅覆盖安装；失败停止，不接受历史卸载开关。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="遇见"
VERSION="2.0.3.0"
PKG="com.kqengine.meet"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
md5f() { md5 -q "$1" 2>/dev/null || md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}" >&2; exit 1; }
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
  # 历史配置或环境开关不是本次破坏性操作的授权凭据。
  echo "BLOCKED: 覆盖安装失败；本入口不会卸载或清数据，需单独确认范围后走受控流程" >&2
  exit 3
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
{
  printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')"
  printf 'serial=%s\npackage=%s\n' "$SERIAL" "$PKG"
} > "$INSTALL_OK"
echo "[install] done: $PKG"
