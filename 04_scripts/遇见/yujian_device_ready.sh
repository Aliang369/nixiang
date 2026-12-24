#!/usr/bin/env bash
# 遇见：锁定已授权雷电实例并只读记录目标包身份（第一阶段，不安装/不改包）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
GAME="遇见"
PKG="${YUJIAN_PKG:-com.kqengine.meet}"
ADB_BIN="${ADB_BIN:-adb}"
command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb missing" >&2; exit 1; }
SERIAL="${YUJIAN_SERIAL:-}"
if [ -z "$SERIAL" ]; then
  for cand in emulator-5556 127.0.0.1:5557; do
    if [ "$($ADB_BIN -s "$cand" get-state 2>/dev/null | tr -d '\r')" = "device" ]; then SERIAL="$cand"; break; fi
  done
fi
[ -n "$SERIAL" ] || { echo "ERROR: 未找到在线的雷电候选设备" >&2; exit 1; }
[ "$($ADB_BIN -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: device $SERIAL not online" >&2; exit 1; }
MODEL="$($ADB_BIN -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')"
ANDROID="$($ADB_BIN -s "$SERIAL" shell getprop ro.build.version.release | tr -d '\r')"
ABI="$($ADB_BIN -s "$SERIAL" shell getprop ro.product.cpu.abi | tr -d '\r')"
ROOT_ID="$($ADB_BIN -s "$SERIAL" shell 'su -c id' 2>/dev/null | tr -d '\r' || true)"
printf '%s\n' "$ROOT_ID" | grep -q 'uid=0' || { echo "ERROR: root unavailable on $SERIAL" >&2; exit 1; }
DUMP="$($ADB_BIN -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')" || { echo "ERROR: dumpsys failed" >&2; exit 1; }
VN="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VC="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
PACKAGE_PATH="$($ADB_BIN -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p' | head -1)"
DEV_MD5=""
if [ -n "$PACKAGE_PATH" ]; then
  DEV_MD5="$($ADB_BIN -s "$SERIAL" shell "su -c 'md5sum $PACKAGE_PATH'" 2>/dev/null | tr -d '\r\n' | awk '{print $1}' || true)"
fi
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
"$NIXIANG_PYTHON" - "$SCRIPT_DIR/device.json" "$SERIAL" "$MODEL" "$ANDROID" "$ABI" "$PKG" "$VN" "$VC" "$PACKAGE_PATH" "$DEV_MD5" "$ROOT_ID" <<'PYDEV'
import json, sys
from pathlib import Path
out, serial, model, android, abi, pkg, vn, vc, path, md5, root = sys.argv[1:]
data = {'game':'遇见','serial':serial,'model':model,'android':android,'abi':abi,'package':pkg,'version_name':vn,'version_code':vc,'package_path':path,'device_apk_md5':md5,'root':root}
Path(out).write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
PYDEV
cat <<EOF
serial=$SERIAL
model=$MODEL
android=$ANDROID
abi=$ABI
package=$PKG
versionName=$VN
versionCode=$VC
package_path=${PACKAGE_PATH:-<none>}
device_apk_md5=$DEV_MD5
root=$ROOT_ID
state_file=$SCRIPT_DIR/.device_serial
EOF
