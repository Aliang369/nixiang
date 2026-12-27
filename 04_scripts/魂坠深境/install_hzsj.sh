#!/usr/bin/env bash
# 魂坠深境 1.2.0 装机：默认覆盖；异签名仅在用户明确授权后 HZSJ_ALLOW_UNINSTALL=1 卸载重装（不备份数据）。
# 目标设备固定：雷电模拟器-2 = emulator-5558。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="魂坠深境"
VERSION="1.2.0"
PKG="com.chillyroom.containerofsoul.yw"
SERIAL="${SERIAL:-emulator-5558}"
APK="${HZSJ_APK:-$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_hzsj-releaseSigned.apk}"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
md5f() { md5sum "$1" | awk '{print $1}'; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk=$APK md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${HZSJ_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；未获卸载重装确认时拒绝卸载" >&2
    exit 1
  fi
  echo "[install] 用户已明确授权卸载官方包并安装星光版（不备份应用数据）"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s %s\n' "$APK_MD5" "$APK" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
