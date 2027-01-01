#!/usr/bin/env bash
# 苍翼：混沌效应装机：仅覆盖安装；失败停止，不接受历史卸载开关。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="苍翼：混沌效应"
VERSION="1.1.8"
PKG="com.actgames.bbee"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
if [ "${CYHDXY_DIAG:-0}" = "1" ]; then
  APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_cyhdxy-diag.apk"
  INSTALL_OK="$SCRIPT_DIR/.install_diag_ok"
  VARIANT="diag"
else
  APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_cyhdxy-releaseSigned.apk"
  INSTALL_OK="$SCRIPT_DIR/.install_ok"
  VARIANT="release"
fi
md5f() { md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}（先跑 device_ready_cyhdxy.sh）" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ -n "$SERIAL" ] || { echo "ERROR: empty serial" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] variant=$VARIANT apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
INSTALL_OUT="$(adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH" 2>&1 || true)"
printf '%s\n' "$INSTALL_OUT"
if ! printf '%s\n' "$INSTALL_OUT" | grep -q 'Success'; then
  if ! printf '%s\n' "$INSTALL_OUT" | grep -qE 'INSTALL_FAILED_UPDATE_INCOMPATIBLE|signatures do not match'; then
    echo "ERROR: 覆盖安装失败且原因不是签名冲突，禁止卸载重装" >&2
    exit 1
  fi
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
