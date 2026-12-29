#!/usr/bin/env bash
# 冒险与征途正式包运行锚点只读预检（不自动点击/玩法测试；等用户手动验收）。
set -euo pipefail
export PATH="/c/Users/Administrator/AppData/Local/Android/Sdk/platform-tools:$PATH"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="冒险与征途"
VERSION="1.5.9"
PKG="com.mxyzt.gzmy"
FINAL="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_mxyzt-releaseSigned.apk"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
[ -f "$FINAL" ] || { echo "ERROR: missing final APK" >&2; exit 1; }
PID="$(adb -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | awk '{print $1}')"
[ -n "$PID" ] || { echo "ERROR: game process not running" >&2; exit 1; }
LOCAL_MD5="$(md5sum "$FINAL" | awk '{print $1}')"
DEV_MD5="$(adb -s "$SERIAL" shell "su -c 'md5sum /data/app/*/$PKG-*/base.apk'" 2>/dev/null | tr -d '\r' | awk '{print $1}' | head -1)"
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: installed APK differs local=$LOCAL_MD5 device=$DEV_MD5" >&2; exit 1; }
LOG="$NIXIANG/13_scratch/mxyzt_runtime_log.txt"
adb -s "$SERIAL" logcat -d -v time > "$LOG"
for pat in 'guard available=true' 'overlay host initialized' 'attached to com.hdwj.afk.MainActivity' '[mxyzt] hook so loaded' '[mxyzt] sync kill='; do
  grep -Fq "$pat" "$LOG" || { echo "ERROR: missing runtime anchor: $pat" >&2; exit 1; }
done
if grep -Eq 'payload denied|FATAL EXCEPTION|ANR in com.mxyzt.gzmy' "$LOG"; then
  echo "ERROR: runtime failure in logcat" >&2
  exit 1
fi
echo "DONE runtime_startup pid=$PID installed_md5=$DEV_MD5"