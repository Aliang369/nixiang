#!/usr/bin/env bash
# 苍翼：混沌效应装机：默认覆盖安装；仅在显式设置 CYHDXY_ALLOW_UNINSTALL=1（当轮用户已授权卸载重装）时，签名冲突才卸载官方版重装（不备份数据）。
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
  if [ "${CYHDXY_ALLOW_UNINSTALL:-0}" = "1" ]; then
    echo "[install] 签名冲突且 CYHDXY_ALLOW_UNINSTALL=1（当轮已授权），卸载 $PKG 后重装（不备份数据）"
    adb -s "$SERIAL" uninstall "$PKG" >/dev/null
    INSTALL_OUT="$(adb -s "$SERIAL" install --user 0 "$APK_PUSH" 2>&1 || true)"
    printf '%s\n' "$INSTALL_OUT"
    printf '%s\n' "$INSTALL_OUT" | grep -q 'Success' || { echo "ERROR: 卸载后重装仍失败" >&2; exit 1; }
  else
    echo "BLOCKED: 覆盖安装失败；未设置 CYHDXY_ALLOW_UNINSTALL=1，不卸载或清数据" >&2
    exit 3
  fi
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
{
  printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')"
  printf 'serial=%s\npackage=%s\n' "$SERIAL" "$PKG"
} > "$INSTALL_OK"
echo "[install] done: $PKG"
