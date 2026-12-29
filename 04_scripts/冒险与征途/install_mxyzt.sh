#!/usr/bin/env bash
# 冒险与征途装机：用户已明确授权卸载官方包并安装星光版（清数据、不备份存档）。
# 用法: MXYZT_APK=<apk> bash 04_scripts/冒险与征途/install_mxyzt.sh
set -euo pipefail
export MSYS_NO_PATHCONV=1
export PATH="/c/Users/Administrator/AppData/Local/Android/Sdk/platform-tools:$PATH"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="冒险与征途"
VERSION="1.5.9"
PKG="com.mxyzt.gzmy"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
[ "$SERIAL" = "emulator-5558" ] || { echo "ERROR: 只允许雷电模拟器-2 emulator-5558，实际 $SERIAL" >&2; exit 1; }
APK="${MXYZT_APK:-$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_mxyzt-releaseSigned.apk}"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5sum "$APK" | awk '{print $1}')"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk=$APK md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${MXYZT_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；未设置 MXYZT_ALLOW_UNINSTALL=1 时拒绝卸载" >&2
    exit 1
  fi
  echo "[install] 用户已明确授权卸载官方包并安装星光正式包（清数据、不备份存档）"
  adb -s "$SERIAL" uninstall "$PKG" || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s %s\n' "$APK_MD5" "$APK" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"