#!/usr/bin/env bash
# 异环：雷电实例只读识别（root + 当前安装官方原版）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SERIAL="${SERIAL:-emulator-5554}"
STATE="$(adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')"
[ "$STATE" = "device" ] || { echo "ERROR: device $SERIAL not ready" >&2; exit 1; }
adb -s "$SERIAL" shell "su -c id" >/dev/null 2>&1 || { echo "ERROR: root unavailable" >&2; exit 1; }
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
echo "[device_ready] serial=$SERIAL root=ok"
