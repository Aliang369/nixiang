#!/usr/bin/env bash
# 境界刀鸣九游运行证据预检：只读当前模拟器 logcat，不自动点击/玩法测试。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
FINAL="$NIXIANG/08_output/境界刀鸣九游/境界刀鸣九游_1.45.225098_jjdm-jy-releaseSigned.apk"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
PKG="com.hermes.blade.aligames"
REQ_LUA="${1:-}"
[ -f "$FINAL" ] || { echo "ERROR: missing final APK" >&2; exit 1; }
PID="$(adb -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | awk '{print $1}')"
[ -n "$PID" ] || { echo "ERROR: game process not running" >&2; exit 1; }
LOCAL_MD5="$(md5sum "$FINAL" | awk '{print $1}')"
DEV_MD5="$(adb -s "$SERIAL" shell "su -c 'md5sum /data/app/*/com.hermes.blade.aligames-*/base.apk'" 2>/dev/null | tr -d '\r' | awk '{print $1}')"
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: installed APK differs local=$LOCAL_MD5 device=$DEV_MD5" >&2; exit 1; }
LOGFILE="$NIXIANG/13_scratch/jjdm9y_runtime_log.$$"
mkdir -p "$NIXIANG/13_scratch"
trap 'rm -f "$LOGFILE"' EXIT
adb -s "$SERIAL" logcat -d -v time > "$LOGFILE"
for pat in 'payload: verified core=' 'guard available=true' 'SignatureKiller mounted' '[Jjdm] hook so loaded'; do
  grep -Fq "$pat" "$LOGFILE" || { echo "ERROR: missing runtime anchor: $pat" >&2; exit 1; }
done
if [ "$REQ_LUA" = "--require-lua" ]; then
  grep -Fq '[Jjdm] lua patch installed' "$LOGFILE" || { echo "ERROR: missing runtime anchor: [Jjdm] lua patch installed" >&2; exit 1; }
fi
if grep -Eq 'payload denied|FATAL EXCEPTION|StarryDiag' "$LOGFILE"; then
  echo "ERROR: runtime failure or diagnostic leak in final release log" >&2
  exit 1
fi
echo "DONE runtime_startup pid=$PID installed_md5=$DEV_MD5"
