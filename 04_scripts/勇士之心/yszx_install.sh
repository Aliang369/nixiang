#!/usr/bin/env bash
# 勇士之心：用户已确认允许卸载官方原版并安装星光版，不做任何数据备份。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$(cygpath -m "$NIXIANG/08_output/勇士之心/勇士之心_1.0.7_xgyx-releaseSigned.apk")"
PKG="com.fightingstars.games.warrior"
SERIAL="${YSZX_SERIAL:-emulator-5556}"
[ -s "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
echo "$SERIAL" > "$SCRIPT_DIR/.device_serial"
bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" --apk "$APK" --pkg "$PKG" --serial "$SERIAL" --clean --no-reserve
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
adb -s "$SERIAL" shell am force-stop "$PKG" >/dev/null 2>&1 || true
adb -s "$SERIAL" shell am start -n "$PKG/dev.mars.secure.StubActivity"
echo "[install] launched $PKG"
