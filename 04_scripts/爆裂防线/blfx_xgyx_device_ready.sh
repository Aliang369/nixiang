#!/usr/bin/env bash
# 爆裂防线 目标设备就位核对（雷电模拟器-1 = index 1 = emulator-5556，只读核对）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
SERIAL="emulator-5556"
PKG="com.muyegame.blfx"
export NIXIANG_LDPLAYER_CONSOLE="${NIXIANG_LDPLAYER_CONSOLE:-E:/leidian/LDPlayer14/ldconsole.exe}"
export NIXIANG_LDPLAYER_INDEX="${NIXIANG_LDPLAYER_INDEX:-1}"
"$NIXIANG_PYTHON" - "$SERIAL" <<'PY'
import sys, pathlib
sys.path.insert(0, '04_scripts/_common')
from ldplayer_identity import observe
serial = sys.argv[1]
console = 'E:/leidian/LDPlayer14/ldconsole.exe'
idx = 1
r = observe(console, idx, serial=serial)
print('identity PASS: index=%d serial=%s boot_id=%s' % (r['scope']['index'], r['facts']['serial'], r['facts']['boot_id']))
PY
ST="$(adb -s "$SERIAL" get-state | tr -d '\r')"
[ "$ST" = "device" ] || { echo "ERROR: $SERIAL state=$ST" >&2; exit 1; }
ROOT_ID="$(adb -s "$SERIAL" shell "su -c 'id'" 2>/dev/null | tr -d '\r')"
echo "$ROOT_ID" | grep -q "uid=0" || { echo "ERROR: $SERIAL 无 root（${ROOT_ID}）" >&2; exit 1; }
ABILIST="$(adb -s "$SERIAL" shell getprop ro.product.cpu.abilist | tr -d '\r')"
echo "$ABILIST" | grep -q "arm64-v8a" || { echo "ERROR: $SERIAL abilist 不支持 arm64-v8a: $ABILIST" >&2; exit 1; }
printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
{
  printf 'serial=%s\n' "$SERIAL"
  printf 'ldplayer_index=1\n'
  printf 'abilist=%s\n' "$ABILIST"
  printf 'pre_install_pm_path=%s\n' "$(adb -s "$SERIAL" shell pm path "$PKG" | tr -d '\r')"
  adb -s "$SERIAL" shell dumpsys package "$PKG" 2>/dev/null | grep -E "versionCode=|versionName=" | head -2 || true
} > "$SCRIPT_DIR/.device_ready.txt"
echo "[device_ready] OK serial=$SERIAL root=ok abilist=$ABILIST"
