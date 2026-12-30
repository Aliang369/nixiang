#!/usr/bin/env bash
# 山海幻境：锁定指定设备（默认雷电模拟器-2），确认 root，并只读核对目标包已安装。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STATE_FILE="$SCRIPT_DIR/.device_serial"
ADB_BIN="${ADB_BIN:-adb}"
PKG="com.chx.shhj"
EXPECTED_SERIAL="${EXPECTED_SERIAL:-emulator-5558}"

command -v "$ADB_BIN" >/dev/null || { echo "错误: adb 不可用" >&2; exit 1; }

[[ -n "$EXPECTED_SERIAL" ]] || { echo "错误: 未指定目标设备 serial" >&2; exit 1; }
if ! "$ADB_BIN" devices | tr -d '\r' | awk -v s="$EXPECTED_SERIAL" 'NR > 1 && $2 == "device" && $1 == s {found=1} END{exit(found?0:1)}'; then
  echo "错误: 指定设备 ${EXPECTED_SERIAL} 不在线；拒绝操作其他设备" >&2
  "$ADB_BIN" devices -l >&2
  exit 1
fi
SERIAL="$EXPECTED_SERIAL"

MODEL="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
ANDROID="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
ABI="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
PACKAGE_PATH="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p' | head -1)"
[[ -n "$PACKAGE_PATH" ]] || { echo "错误: 设备未安装 $PKG" >&2; exit 1; }

ROOT_ID="$("$ADB_BIN" -s "$SERIAL" shell "su -c id" 2>/dev/null | tr -d '\r' || true)"
if ! printf '%s\n' "$ROOT_ID" | grep -q 'uid=0'; then
  ROOT_ID="$("$ADB_BIN" -s "$SERIAL" shell "su 0 id" 2>/dev/null | tr -d '\r' || true)"
fi
printf '%s\n' "$ROOT_ID" | grep -q 'uid=0' || { echo "错误: 设备未取得 root shell" >&2; exit 1; }

printf '%s\n' "$SERIAL" > "$STATE_FILE"
cat <<EOF
serial=$SERIAL
model=$MODEL
android=$ANDROID
abi=$ABI
package=$PKG
package_path=$PACKAGE_PATH
root=$ROOT_ID
state_file=$STATE_FILE
EOF
