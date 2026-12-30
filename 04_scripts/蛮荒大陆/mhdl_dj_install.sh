#!/usr/bin/env bash
set -euo pipefail
ROOT="${NIXIANG_ROOT:-/e/nixiang}"
source "$ROOT/04_scripts/_common/env.sh"
SERIAL="${ANDROID_SERIAL:-emulator-5558}"
APK="$ROOT/08_output/蛮荒大陆/蛮荒大陆_1.0_mhdldj-releaseSigned.apk"
[[ -f "$APK" ]] || { echo "ERROR: release APK missing" >&2; exit 1; }
if [[ "${MHDL_DJ_UNINSTALL_OLD:-0}" = "1" ]]; then
  echo "[install] uninstalling existing $SERIAL package com.hegu.dnf.test by explicit confirmation"
  adb -s "$SERIAL" uninstall com.hegu.dnf.test
fi
adb -s "$SERIAL" install -r -d "$APK"
bash "$ROOT/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" com.hegu.dnf.test "$APK"
echo "install verify PASS"
