#!/usr/bin/env bash
# 月圆之夜星光版安装：默认覆盖；异签名需卸载官方包时须显式 YYZY_ALLOW_UNINSTALL=1。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
PKG="com.ztgame.yyzy"
APK="${YYZY_APK_OVERRIDE:-$NIXIANG/08_output/月圆之夜/月圆之夜_1.6.30.5_vc415_yyzy-releaseSigned.apk}"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
[ "$SERIAL" = "emulator-5554" ] || { echo "ERROR: unexpected serial $SERIAL" >&2; exit 1; }
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${YYZY_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（异签名）；未获卸载重装确认时拒绝卸载" >&2; exit 1;
  fi
  adb -s "$SERIAL" uninstall "$PKG" >/dev/null || true
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
printf '%s %s\n' "$(md5sum "$APK" | awk '{print $1}')" "$(date '+%Y-%m-%d %H:%M:%S')" > "$SCRIPT_DIR/.install_ok"
echo "DONE install $PKG"
