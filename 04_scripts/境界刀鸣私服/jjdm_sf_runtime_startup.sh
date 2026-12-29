#!/usr/bin/env bash
# 境界刀鸣私服运行证据预检：只读当前模拟器 logcat，不自动点击/玩法测试。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
FINAL="$NIXIANG/08_output/境界刀鸣私服/境界刀鸣私服_1.27.174003_jjdm-sf-releaseSigned.apk"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
PKG="com.blade.bd"
REQ_LUA="${1:-}"
[ -f "$FINAL" ] || { echo "ERROR: missing final APK" >&2; exit 1; }
PID="$(adb -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | awk '{print $1}')"
[ -n "$PID" ] || { echo "ERROR: game process not running" >&2; exit 1; }
LOCAL_MD5="$(md5sum "$FINAL" | awk '{print $1}')"
DEV_MD5="$(adb -s "$SERIAL" shell "su -c 'md5sum /data/app/*/com.blade.bd-*/base.apk'" 2>/dev/null | tr -d '\r' | awk '{print $1}')"
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: installed APK differs local=$LOCAL_MD5 device=$DEV_MD5" >&2; exit 1; }
LOGFILE="$NIXIANG/13_scratch/jjdmsf_runtime_log.$$"
mkdir -p "$NIXIANG/13_scratch"
trap 'rm -f "$LOGFILE"' EXIT
adb -s "$SERIAL" logcat -d -v time > "$LOGFILE"
# 启动锚点可能已随 logcat 环形缓冲滚出；只读当前缓冲中仍存在的锚点，不重启游戏。
for pat in 'payload: verified core=' 'guard available=true' '[Jjdmsf] hook so loaded'; do
  grep -Fq "$pat" "$LOGFILE" && echo "anchor: $pat" || echo "anchor rotated out of logcat ring: $pat"
done
if [ "$REQ_LUA" = "--require-lua" ]; then
  grep -Fq '[Jjdmsf] lua patch installed' "$LOGFILE" || grep -Fq '[Jjdmsf] sync dmg=' "$LOGFILE" || { echo "ERROR: missing runtime anchor: [Jjdmsf] lua patch installed / sync" >&2; exit 1; }
fi
if grep -Eq 'payload denied|FATAL EXCEPTION|StarryDiag' "$LOGFILE"; then
  echo "ERROR: runtime failure or diagnostic leak in final release log" >&2
  exit 1
fi
echo "DONE runtime_startup pid=$PID installed_md5=$DEV_MD5"
