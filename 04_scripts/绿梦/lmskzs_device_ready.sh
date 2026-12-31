#!/usr/bin/env bash
# 绿梦：时空之声 — 雷电模拟器-2（多开索引 2，emulator-5558）只读识别
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="${LMSKZS_SERIAL:-emulator-5558}"
PKG="${LMSKZS_PKG:-com.zhuziplay.lvmengnew.op}"
[ "$(adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: $SERIAL not device" >&2; exit 1; }
ROOT_ID="$(adb -s "$SERIAL" shell 'su -c id' 2>&1 | tr -d '\r' | head -1)"
case "$ROOT_ID" in *uid=0*) ;; *) echo "ERROR: root unavailable: $ROOT_ID" >&2; exit 1 ;; esac
ABI="$(adb -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
REL="$(adb -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
PATHS="$(adb -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
COUNT="$(printf '%s\n' "$PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
[ "$COUNT" -ge 1 ] || { echo "ERROR: $PKG not installed" >&2; exit 1; }
DUMP="$(adb -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
VN="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VC="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INST="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
echo "serial=$SERIAL root=ok android=$REL abi=$ABI pkg=$PKG versionName=$VN versionCode=$VC installer=$INST primaryCpuAbi=$PRIMARY_ABI paths=$COUNT"
printf '%s\n' "$PATHS" | sed '/^$/d' | sed 's/^/path=/'
[ "$INST" = "com.taptap" ] || { echo "ERROR: installer != com.taptap" >&2; exit 1; }
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
echo "DONE device_ready $SERIAL $VN/$VC"
