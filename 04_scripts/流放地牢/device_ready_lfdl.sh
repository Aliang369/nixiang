#!/usr/bin/env bash
# 流放地牢：锁定雷电实例、确认 root，并只读识别已安装的 TapTap 原版。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STATE_FILE="$SCRIPT_DIR/.device_serial"
PKG="com.lfdl.tap"
ADB_BIN="${ADB_BIN:-adb}"
command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb missing" >&2; exit 1; }

SERIAL="${LFDL_SERIAL:-}"
if [ -z "$SERIAL" ]; then
  if "$ADB_BIN" -s emulator-5554 get-state >/dev/null 2>&1; then
    SERIAL="emulator-5554"
  else
    SERIAL="$("$ADB_BIN" devices | awk 'NR>1 && $2=="device" {print $1; exit}')"
  fi
fi
[ -n "$SERIAL" ] || { echo "ERROR: no online adb device" >&2; exit 1; }
"$ADB_BIN" -s "$SERIAL" get-state >/dev/null || { echo "ERROR: device $SERIAL not online" >&2; exit 1; }

MODEL="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
ANDROID="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
ABI="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
ROOT_ID="$("$ADB_BIN" -s "$SERIAL" shell 'su -c id' 2>/dev/null | tr -d '\r' || true)"
printf '%s\n' "$ROOT_ID" | grep -q 'uid=0' || { echo "ERROR: root unavailable" >&2; exit 1; }

PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
[ -n "$PATHS" ] || { echo "ERROR: package $PKG not installed" >&2; exit 1; }
PACKAGE_PATH="$(printf '%s\n' "$PATHS" | head -1)"
PKG_DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
INSTALLER="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
FIRST_INSTALL="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*firstInstallTime=//p' | head -1)"
LAST_UPDATE="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*lastUpdateTime=//p' | head -1)"
VERSION_NAME="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*versionCode=\([0-9][0-9]*\).*/\1/p' | head -1)"
DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $PACKAGE_PATH'" 2>/dev/null | tr -d '\r\n' | awk '{print $1}' || true)"
DEV_SIZE="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'stat -c %s $PACKAGE_PATH'" 2>/dev/null | tr -d '\r\n' || true)"

printf '%s\n' "$SERIAL" > "$STATE_FILE"
cat <<EOF
serial=$SERIAL
model=$MODEL
android=$ANDROID
abi=$ABI
package=$PKG
version_name=$VERSION_NAME
version_code=$VERSION_CODE
installer=$INSTALLER
first_install=$FIRST_INSTALL
last_update=$LAST_UPDATE
package_paths=$(printf '%s\n' "$PATHS" | paste -sd, -)
device_apk_md5=$DEV_MD5
device_apk_size=$DEV_SIZE
root=$ROOT_ID
state_file=$STATE_FILE
EOF
