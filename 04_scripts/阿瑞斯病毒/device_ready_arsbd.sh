#!/usr/bin/env bash
# 阿瑞斯病毒：锁定雷电实例、确认 root，并只读记录当前已安装的斌哥改包身份。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"

PKG="com.zzonegame.aresvirus"
SERIAL="${ARSBD_SERIAL:-emulator-5554}"
ADB_BIN="${ADB_BIN:-adb}"
PY_BIN="${NIXIANG_PYTHON:-python3}"
STATE_FILE="$SCRIPT_DIR/.device_serial"
META_FILE="$SCRIPT_DIR/device_info.json"

command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb missing" >&2; exit 1; }
"$ADB_BIN" -s "$SERIAL" get-state >/dev/null 2>&1 || { echo "ERROR: device $SERIAL not online" >&2; exit 1; }

MODEL="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
ANDROID="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
ABI="$("$ADB_BIN" -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
ROOT_ID="$("$ADB_BIN" -s "$SERIAL" shell 'su -c id' 2>/dev/null | tr -d '\r' || true)"
printf '%s\n' "$ROOT_ID" | grep -q 'uid=0' || { echo "ERROR: root unavailable" >&2; exit 1; }

PKG_DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
[ -n "$PKG_DUMP" ] || { echo "ERROR: package $PKG not installed" >&2; exit 1; }
PACKAGE_PATH="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p' | head -1)"
[ -n "$PACKAGE_PATH" ] || { echo "ERROR: cannot resolve $PKG base path" >&2; exit 1; }
VERSION_NAME="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*versionCode=\([0-9][0-9]*\).*/\1/p' | head -1)"
INSTALLER="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
SPLITS="$(printf '%s\n' "$PKG_DUMP" | sed -n 's/^[[:space:]]*splits=//p' | head -1)"
PID="$("$ADB_BIN" -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | awk '{print $1}')"
FOREGROUND="$("$ADB_BIN" -s "$SERIAL" shell "dumpsys window | grep -m1 'mCurrentFocus=' || true" | tr -d '\r' | sed 's/.*mCurrentFocus=//')"
DEV_SIZE="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'stat -c %s $PACKAGE_PATH'" 2>/dev/null | tr -d '\r\n' || true)"
DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $PACKAGE_PATH'" 2>/dev/null | tr -d '\r\n' | awk '{print $1}' || true)"

printf '%s\n' "$SERIAL" > "$STATE_FILE"
"$PY_BIN" - "$META_FILE" "$SERIAL" "$MODEL" "$ANDROID" "$ABI" "$PKG" "$VERSION_NAME" "$VERSION_CODE" "$INSTALLER" "$PRIMARY_ABI" "$SPLITS" "$PID" "$FOREGROUND" "$PACKAGE_PATH" "$DEV_SIZE" "$DEV_MD5" "$ROOT_ID" <<'PY'
import json, sys
out = sys.argv[1]
keys = ["serial","model","android","abi","package","version_name","version_code","installer","primary_cpu_abi","splits","pid","foreground","package_path","device_apk_size","device_apk_md5","root_id"]
vals = sys.argv[2:]
data = dict(zip(keys, vals))
if data.get("version_code", "").isdigit(): data["version_code"] = int(data["version_code"])
if data.get("device_apk_size", "").isdigit(): data["device_apk_size"] = int(data["device_apk_size"])
open(out, "w", encoding="utf-8").write(json.dumps(data, ensure_ascii=False, indent=2) + "\n")
PY

echo "serial=$SERIAL model=$MODEL android=$ANDROID abi=$ABI"
echo "package=$PKG version=$VERSION_NAME vc=$VERSION_CODE installer=$INSTALLER pid=$PID"
echo "foreground=$FOREGROUND"
echo "remote=$PACKAGE_PATH"
echo "device_size=$DEV_SIZE device_md5=$DEV_MD5"
echo "state=$STATE_FILE"
