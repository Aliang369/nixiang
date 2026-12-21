#!/usr/bin/env bash
# 疾风骑士：锁定雷电模拟器、确认 root，并只读核对目标包（官方原版）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STATE_FILE="$SCRIPT_DIR/.device_serial"
SERIAL="${JFQS_SERIAL:-emulator-5554}"
PKG="com.emay.wxsy.topon"
ADB_BIN="${ADB_BIN:-adb}"
command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb missing" >&2; exit 1; }
"$ADB_BIN" -s "$SERIAL" get-state >/dev/null || { echo "ERROR: device $SERIAL not online" >&2; exit 1; }
MODEL="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
ANDROID="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
ABI="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
ROOT_ID="$("$ADB_BIN" -s "$SERIAL" shell 'su -c id' 2>/dev/null | tr -d '\r' || true)"
printf '%s\n' "$ROOT_ID" | grep -q 'uid=0' || { echo "ERROR: root unavailable" >&2; exit 1; }
PACKAGE_PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
PATH_COUNT="$(printf '%s\n' "$PACKAGE_PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
[ "$PATH_COUNT" -eq 1 ] || { echo "ERROR: expected one installed base APK, got $PATH_COUNT" >&2; printf '%s\n' "$PACKAGE_PATHS" >&2; exit 1; }
PACKAGE_PATH="$PACKAGE_PATHS"
DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $PACKAGE_PATH'" 2>/dev/null | tr -d '\r\n' | awk '{print $1}' || true)"
printf '%s\n' "$SERIAL" > "$STATE_FILE"
cat <<EOF
serial=$SERIAL
model=$MODEL
android=$ANDROID
abi=$ABI
package=$PKG
package_path=$PACKAGE_PATH
device_apk_md5=$DEV_MD5
root=$ROOT_ID
state_file=$STATE_FILE
EOF
