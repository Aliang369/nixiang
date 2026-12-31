#!/usr/bin/env bash
# 苍翼：混沌效应：锁定雷电模拟器、确认 root，并只读核对目标包。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
STATE_FILE="$SCRIPT_DIR/.device_serial"
SERIAL="${CYHDXY_SERIAL:-emulator-5556}"
PKG="com.actgames.bbee"
ADB_BIN="${ADB_BIN:-adb}"
command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb missing" >&2; exit 1; }
"$ADB_BIN" -s "$SERIAL" get-state >/dev/null || { echo "ERROR: device $SERIAL not online" >&2; exit 1; }
MODEL="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
ANDROID="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
ABI="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
ROOT_ID="$("$ADB_BIN" -s "$SERIAL" shell 'su -c id' 2>/dev/null | tr -d '\r' || true)"
printf '%s\n' "$ROOT_ID" | grep -q 'uid=0' || { echo "ERROR: root unavailable" >&2; exit 1; }
PACKAGE_PATH="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p' | head -1)"
VER="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r' | sed -n 's/.*versionName=//p' | head -1)"
VC="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r' | sed -n 's/.*versionCode=//p' | head -1 | awk '{print $1}')"
DEV_MD5=""
if [ -n "$PACKAGE_PATH" ]; then
  DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $PACKAGE_PATH'" 2>/dev/null | tr -d '\r\n' | awk '{print $1}' || true)"
fi
printf '%s\n' "$SERIAL" > "$STATE_FILE"
cat <<EOF
serial=$SERIAL
model=$MODEL
android=$ANDROID
abi=$ABI
package=$PKG
version=${VER:-<none>}
version_code=${VC:-<none>}
package_path=${PACKAGE_PATH:-<none>}
device_apk_md5=$DEV_MD5
root=$ROOT_ID
state_file=$STATE_FILE
EOF