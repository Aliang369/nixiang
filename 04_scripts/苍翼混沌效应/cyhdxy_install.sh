#!/usr/bin/env bash
# 苍翼：混沌效应 星光版装机：默认覆盖安装；异签名且用户已授权时 CYHDXY_ALLOW_UNINSTALL=1 走卸载重装（不备份）。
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
  if [ "${CYHDXY_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；用户已授权卸载重装时请设 CYHDXY_ALLOW_UNINSTALL=1" >&2
    exit 1
  fi
  echo "[install] 已授权卸载原版并重装（不备份数据）"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  # 清理可能残留的旧 UID 外置数据，避免卸载重装后启动卡住（用户已授权不备份）
  adb -s "$SERIAL" shell "su -c 'rm -rf /sdcard/Android/data/com.actgames.bbee /sdcard/Android/obb/com.actgames.bbee'" || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
