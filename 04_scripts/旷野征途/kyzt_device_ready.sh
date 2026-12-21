#!/usr/bin/env bash
# 旷野征途：雷电实例只读识别（serial / root / 当前安装官方原版）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="${KYZT_SERIAL:-emulator-5554}"
PKG="com.xf.kyzt"
[ "$(adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: $SERIAL not device" >&2; exit 1; }
ROOT_ID="$(adb -s "$SERIAL" shell 'su -c id' 2>&1 | tr -d '\r' | head -1)"
case "$ROOT_ID" in *uid=0*) ;; *) echo "ERROR: root unavailable: $ROOT_ID" >&2; exit 1 ;; esac
PATHS="$(adb -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
[ "$(printf '%s\n' "$PATHS" | sed '/^$/d' | wc -l | tr -d ' ')" = "1" ] || { echo "ERROR: pm path != 1" >&2; exit 1; }
DUMP="$(adb -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
VN="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VC="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INST="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
echo "serial=$SERIAL root=ok versionName=$VN versionCode=$VC installer=$INST path=$PATHS"
[ "$INST" = "com.taptap" ] || { echo "ERROR: installer != com.taptap" >&2; exit 1; }
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
echo "DONE device_ready $SERIAL $VN/$VC"
