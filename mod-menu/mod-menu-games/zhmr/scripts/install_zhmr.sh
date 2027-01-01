#!/usr/bin/env bash
# 战魂铭人 3.9.0 星光版装机（新 mod-menu 形态）
# 历史卸载许可不自动沿用；覆盖安装失败时停止，不删除用户数据。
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
  # 历史配置或环境开关不是本次破坏性操作的授权凭据。
  echo "BLOCKED: 覆盖安装失败；本入口不会卸载或清数据，需单独确认范围后走受控流程" >&2
  exit 3
fi
echo "[install] 校验设备包与本地一致"
adb -s "$SERIAL" shell dumpsys package "$PKG" | grep -E "versionCode=|versionName=|codePath=" | head -4
DEV_PATH="$(adb -s "$SERIAL" shell pm path "$PKG" | sed -n "s/^package://p" | tr -d '\r')"
[ -n "$DEV_PATH" ] || { echo "ERROR: package not installed" >&2; exit 1; }
DMD5="$(adb -s "$SERIAL" shell "su -c 'md5sum $DEV_PATH'" | awk '{print $1}')"
[ "$DMD5" = "$APK_MD5" ] || { echo "ERROR: device md5 $DMD5 != local $APK_MD5" >&2; exit 1; }
echo "[install] device md5 OK = $DMD5"
{
  printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')"
  printf 'serial=%s\npackage=%s\n' "$SERIAL" "$PKG"
} > "$INSTALL_OK"
echo "[install] done: $PKG"
