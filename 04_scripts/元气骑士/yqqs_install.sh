#!/usr/bin/env bash
# 元气骑士 8.9.0 星光版 yqqs 装机：用户已授权卸载原版并清应用数据（不备份）。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="元气骑士"
VERSION="8.9.0"
PKG="com.ChillyRoom.DungeonShooter"
SERIAL="${YQQS_SERIAL:-${SERIAL:-emulator-5556}}"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_yqqs-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
md5f() { md5 -q "$1" 2>/dev/null || md5sum "$1" | awk '{print $1}'; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
echo "[install] 先尝试同签名覆盖安装（保留账号登录与菜单设置）"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  echo "[install] 覆盖安装失败；用户已授权卸载原版并清除应用数据（不备份）"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null 2>&1 || true
  adb -s "$SERIAL" shell "su -c 'rm -rf /data/data/com.ChillyRoom.DungeonShooter /sdcard/Android/data/com.ChillyRoom.DungeonShooter'" || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
