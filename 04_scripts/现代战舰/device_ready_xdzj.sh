#!/usr/bin/env bash
# 现代战舰 — 目标设备核对：雷电模拟器-1 = emulator-5556（index 1），要求 root
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="emulator-5556"
PKG="com.Shooter.ModernWarships"
adbr() { MSYS_NO_PATHCONV=1 command adb "$@"; }
ST="$(adbr -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')"
[ "$ST" = "device" ] || { echo "ERROR: $SERIAL state=$ST" >&2; exit 1; }
ID="$(adbr -s "$SERIAL" shell "su -c id" 2>/dev/null | tr -d '\r')"
printf '%s' "$ID" | grep -q "uid=0" || { echo "ERROR: $SERIAL 未满足 root ($ID)" >&2; exit 1; }
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
echo "[device_ready] serial=$SERIAL root=ok pkg_installed=$(adbr -s "$SERIAL" shell pm path "$PKG" 2>/dev/null | tr -d '\r' | head -1)"
