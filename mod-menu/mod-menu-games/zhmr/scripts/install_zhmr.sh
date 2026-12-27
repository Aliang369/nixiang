#!/usr/bin/env bash
# 战魂铭人 3.9.0 星光版装机（新 mod-menu 形态）
# 用户 2026-12-27 明确授权：可卸载雷电-2 上的 TapTap 官方包并安装星光版，不做任何数据备份。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../../../.." && pwd)"
GAME="战魂铭人"
PKG="com.chillyroom.zhmr.yw"
SERIAL="emulator-5558"          # 雷电模拟器-2（ldconsole index=2）
APK="$NIXIANG/08_output/$GAME/${GAME}_3.9.0_zhmr-xgyx-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5sum "$APK" | awk '{print $1}')"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
echo "[install] 覆盖安装尝试（同签名则跳过卸载）"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  echo "[install] 签名冲突 ⇒ 按用户授权卸载官方包并安装星光版（不备份数据）"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
echo "[install] 校验设备包与本地一致"
adb -s "$SERIAL" shell dumpsys package "$PKG" | grep -E "versionCode=|versionName=|codePath=" | head -4
DEV_PATH="$(adb -s "$SERIAL" shell pm path "$PKG" | sed -n "s/^package://p" | tr -d '\r')"
[ -n "$DEV_PATH" ] || { echo "ERROR: package not installed" >&2; exit 1; }
DMD5="$(adb -s "$SERIAL" shell "su -c 'md5sum $DEV_PATH'" | awk '{print $1}')"
[ "$DMD5" = "$APK_MD5" ] || { echo "ERROR: device md5 $DMD5 != local $APK_MD5" >&2; exit 1; }
echo "[install] device md5 OK = $DMD5"
printf '%s %s' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
