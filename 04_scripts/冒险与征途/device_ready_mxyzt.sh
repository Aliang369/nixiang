#!/usr/bin/env bash
# 冒险与征途：只读识别雷电模拟器-2、root 与当前安装的 TapTap 官方原版。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SERIAL="${MXYZT_SERIAL:-emulator-5558}"
PKG="com.mxyzt.gzmy"
ADB_BIN="${ADB_BIN:-adb}"
command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb 不可用" >&2; exit 1; }
if [ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" != "device" ]; then
  echo "ERROR: 目标设备 $SERIAL 不在 device 状态" >&2
  "$ADB_BIN" devices -l >&2 || true
  exit 1
fi
ROOT_ID="$("$ADB_BIN" -s "$SERIAL" shell 'su -c id' 2>&1 | tr -d '\r' | head -1 || true)"
case "$ROOT_ID" in
  *uid=0*) ;;
  *) echo "ERROR: root 不可用: $ROOT_ID" >&2; exit 1 ;;
esac
PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
COUNT="$(printf '%s\n' "$PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
if [ "$COUNT" != "1" ]; then
  echo "ERROR: $PKG APK 路径数为 ${COUNT}，当前只接受单 base APK，拒绝漏拉 split" >&2
  printf '%s\n' "$PATHS" >&2
  exit 1
fi
DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
VN="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VC="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INST="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
[ -n "$VN" ] || { echo "ERROR: 读取 versionName 失败: $PKG" >&2; exit 1; }
[ -n "$VC" ] || { echo "ERROR: 读取 versionCode 失败: $PKG" >&2; exit 1; }
[ "$INST" = "com.taptap" ] || { echo "ERROR: installer=${INST}，不是 TapTap" >&2; exit 1; }
MODEL="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
ANDROID="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
echo "serial=$SERIAL model=$MODEL android=$ANDROID root=ok package=$PKG versionName=$VN versionCode=$VC installer=$INST primaryCpuAbi=$ABI"
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
echo "DONE device_ready $SERIAL $VN/$VC"