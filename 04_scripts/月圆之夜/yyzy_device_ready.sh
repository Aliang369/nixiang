#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SERIAL="${SERIAL:-emulator-5554}"
PKG="com.ztgame.yyzy"
[ "$(adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: $SERIAL not device" >&2; exit 1; }
ROOT_ID="$(adb -s "$SERIAL" shell 'su -c id' 2>&1 | tr -d '\r' | head -1)"
case "$ROOT_ID" in *uid=0*) ;; *) echo "ERROR: root unavailable: $ROOT_ID" >&2; exit 1 ;; esac
DUMP="$(adb -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
VN="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VC="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
[ "$VN" = "1.6.30.5" ] && [ "$VC" = "415" ] || { echo "ERROR: installed version $VN/$VC != 1.6.30.5/415" >&2; exit 1; }
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
echo "DONE device_ready serial=$SERIAL version=$VN/$VC"
