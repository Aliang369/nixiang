#!/usr/bin/env bash
# 伊莫正式包运行证据预检：只读当前模拟器 logcat，不自动点击/玩法测试。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
FINAL="$NIXIANG/08_output/伊莫/伊莫_1.2.0_yimo-releaseSigned.apk"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
PKG="com.x.yimoo.official"
[ -f "$FINAL" ] || { echo "ERROR: missing final APK" >&2; exit 1; }
PID="$(adb -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | awk '{print $1}')"
[ -n "$PID" ] || { echo "ERROR: game process not running" >&2; exit 1; }
LOCAL_MD5="$(md5sum "$FINAL" | awk '{print $1}')"
DEV_MD5="$(adb -s "$SERIAL" shell "su -c 'md5sum /data/app/*/com.x.yimoo.official-*/base.apk'" 2>/dev/null | tr -d '\r' | awk '{print $1}')"
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: installed APK differs local=$LOCAL_MD5 device=$DEV_MD5" >&2; exit 1; }
LOGFILE="/tmp/yimo_runtime_log.$$"
trap 'rm -f "$LOGFILE"' EXIT
adb -s "$SERIAL" logcat -d -v time > "$LOGFILE"
for pat in 'guard available=true' 'SignatureKiller mounted' '[Yimo] patch installed'; do
  grep -Fq "$pat" "$LOGFILE" || { echo "ERROR: missing runtime anchor: $pat" >&2; exit 1; }
done
if grep -Eq 'payload denied|FATAL EXCEPTION|StarryDiag|speed frame:' "$LOGFILE"; then
  echo "ERROR: runtime failure or diagnostic leak in final release log" >&2
  exit 1
fi
echo "DONE runtime_startup pid=$PID installed_md5=$DEV_MD5"
