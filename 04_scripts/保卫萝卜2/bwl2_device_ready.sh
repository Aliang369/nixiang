#!/usr/bin/env bash
# ================================================================
# 保卫萝卜2 真机就绪门禁（唯一在线设备 = f9a116a2，OPD2404 / Android 16）
# 写 .device_serial；只读设备检查，不修改设备设置。
# ================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
ADB_BIN="${ADB_BIN:-adb}"
EXPECTED_SERIAL="${EXPECTED_SERIAL:-f9a116a2}"
STATE_FILE="$SCRIPT_DIR/.device_serial"
PKG=com.carrot.iceworld

command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb 不可用" >&2; exit 1; }
DEVICES="$("$ADB_BIN" devices | tr -d '\r' | awk 'NR > 1 && $2 == "device" {print $1}')"
COUNT="$(printf '%s\n' "$DEVICES" | sed '/^$/d' | wc -l | tr -d ' ')"
[ "$COUNT" -eq 1 ] || { echo "ERROR: 需要恰好一台在线设备，当前 $COUNT" >&2; "$ADB_BIN" devices -l >&2; exit 1; }
SERIAL="$(printf '%s\n' "$DEVICES" | sed -n '1p')"
[ "$SERIAL" = "$EXPECTED_SERIAL" ] || { echo "ERROR: 在线设备是 ${SERIAL}，期望 ${EXPECTED_SERIAL}；拒绝误操作其他设备" >&2; exit 1; }

MODEL="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
RELEASE="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
SDK="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.sdk | tr -d '\r')"
ABI="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
[ "$ABI" = "arm64-v8a" ] || { echo "ERROR: 设备 ABI=${ABI}，不是 arm64-v8a" >&2; exit 1; }

# 就绪门禁：adb 稳定 / 唤醒 / 未锁屏 / 空间 / 时间差（不修改任何设置）
bash "$NIXIANG/04_scripts/_common/device_ready_check.sh" --serial "$SERIAL" --strict --quiet

printf '%s\n' "$SERIAL" > "$STATE_FILE"
CUR="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" 2>/dev/null | tr -d '\r' | sed -n 's/^package://p' | head -1 || true)"
echo "[device_ready] serial=$SERIAL model=$MODEL android=$RELEASE sdk=$SDK abi=$ABI"
if [ -n "$CUR" ]; then
  echo "[device_ready] 设备已装 $PKG: $CUR"
else
  echo "[device_ready] 设备当前未装 ${PKG}（将全新安装）"
fi
