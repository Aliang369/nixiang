#!/usr/bin/env bash
# 东方归言录：用户已确认允许卸载官方原版并安装星光版，明确不做数据备份（--no-reserve）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$(cygpath -m "$NIXIANG/08_output/东方归言录/东方归言录_6.6.0_xgyx-releaseSigned.apk")"
PKG="com.gg.touhoulw"
SERIAL="emulator-5556"
[ -s "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" --apk "$APK" --pkg "$PKG" --serial "$SERIAL" --clean --no-reserve
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
adb -s "$SERIAL" shell am force-stop "$PKG" >/dev/null 2>&1 || true
adb -s "$SERIAL" shell am start -n "$PKG/com.gg.touhoulw.SplashActivity"
echo "[install] launched $PKG; wait for manual functional test"