#!/usr/bin/env bash
# 追迹迷城 1.0.20261231：用户已确认允许卸载官方原版并安装星光版（不备份数据）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$(cygpath -m "$NIXIANG/08_output/追迹迷城/追迹迷城_1.0.20261231_zjmc-releaseSigned.apk")"
PKG="com.TeaMelo.DungeonChasers"
SERIAL="emulator-5556"
CONFIRM="${ZJMC_INSTALL_CONFIRM:-}"
TOKEN_EXPECT="zjmc-install:1.0.20261231:${PKG}:${SERIAL}"
while [[ $# -gt 0 ]]; do
  case "$1" in
    --confirm) CONFIRM="${2:-}"; shift 2 ;;
    --confirm=*) CONFIRM="${1#*=}"; shift ;;
    *) echo "ERROR: unknown arg $1" >&2; exit 2 ;;
  esac
done
[[ -s "$APK" ]] || { echo "ERROR: missing $APK" >&2; exit 1; }
[[ "$CONFIRM" == "$TOKEN_EXPECT" ]] || { echo "拒绝: 需 --confirm $TOKEN_EXPECT" >&2; exit 3; }
bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" --apk "$APK" --pkg "$PKG" --serial "$SERIAL" --clean --no-reserve
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
adb -s "$SERIAL" shell am force-stop "$PKG" >/dev/null 2>&1 || true
adb -s "$SERIAL" shell am start -n "$PKG/com.unity3d.player.PrivacyActivity"
echo "[install] installed and launched $PKG; wait for manual privacy/startup and runtime precheck"
