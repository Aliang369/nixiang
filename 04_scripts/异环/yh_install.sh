#!/usr/bin/env bash
# 异环 1.6.0 星光版 yh 装机：默认覆盖；异签名且用户已授权时 YH_ALLOW_UNINSTALL=1 走卸载重装（不备份）。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="异环"
VERSION="1.6.0"
PKG="com.hottagames.yh.laohu"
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
  if [ "${YH_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；用户已授权卸载重装时请设 YH_ALLOW_UNINSTALL=1" >&2
    exit 1
  fi
  echo "[install] 已授权卸载重装（不备份数据）"
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
# 雷电 x86_64 houdini 兼容：替换已解压 libmsaoaidsec.so 为只导出 JNI_OnLoad 的 stub（仅模拟器测试环境）
LIBDIR="$(adb -s "$SERIAL" shell "su -c 'ls -d /data/app/*/${PKG}-*/lib/arm64 2>/dev/null | head -1'" | tr -d '[:space:]')"
STUB="/data/local/tmp/libmsaoaidsec_stub.so"
if [ -n "$LIBDIR" ] && adb -s "$SERIAL" shell "su -c '[ -f $STUB ]'"; then
  adb -s "$SERIAL" shell "su -c 'cp -f $STUB $LIBDIR/libmsaoaidsec.so && chown system:system $LIBDIR/libmsaoaidsec.so && chmod 755 $LIBDIR/libmsaoaidsec.so && chcon u:object_r:apk_data_file:s0 $LIBDIR/libmsaoaidsec.so'"
  echo "[install] emulator houdini workaround: replaced libmsaoaidsec.so in $LIBDIR"
fi
printf '%s %s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG"
