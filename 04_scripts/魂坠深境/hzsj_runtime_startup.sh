#!/usr/bin/env bash
# 魂坠深境 1.2.0 正式包运行证据预检：只读当前模拟器 logcat，不自动点击/玩法测试。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
FINAL="$NIXIANG/08_output/魂坠深境/魂坠深境_1.2.0_hzsj-releaseSigned.apk"
SERIAL="emulator-5558"
PKG="com.chillyroom.containerofsoul.yw"
[ -f "$FINAL" ] || { echo "ERROR: missing final APK" >&2; exit 1; }
PID="$(adb -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | awk '{print $1}')"
[ -n "$PID" ] || { echo "ERROR: game process not running" >&2; exit 1; }
LOCAL_MD5="$(md5sum "$FINAL" | awk '{print $1}')"
DEV_MD5="$(adb -s "$SERIAL" shell "su -c 'md5sum /data/app/*/com.chillyroom.containerofsoul.yw-*/base.apk'" 2>/dev/null | tr -d '\r' | awk '{print $1}')"
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: installed APK differs local=$LOCAL_MD5 device=$DEV_MD5" >&2; exit 1; }
LOGFILE="/tmp/hzsj_runtime_log.$$"
trap 'rm -f "$LOGFILE"' EXIT
adb -s "$SERIAL" logcat -d -v time > "$LOGFILE"
for pat in 'payload: verified core=' 'payload: hook loaded' 'payload: overlay init ok' 'guard available=true' 'SignatureKiller mounted' 'attached to com.chillyroomsdk.sdkbridge.BasePlayerActivity' '[Hzsj] ready v14'; do
  grep -Fq "$pat" "$LOGFILE" || { echo "ERROR: missing runtime anchor: $pat" >&2; exit 1; }
done
if grep -Eq 'payload denied|FATAL EXCEPTION|Fatal signal 11' "$LOGFILE"; then
  echo "ERROR: runtime failure in final release log" >&2
  exit 1
fi
if grep -Fq '就绪门时间兜底' "$LOGFILE"; then
  echo "NOTE: il2cpp_init 就绪门在 Houdini 下解析失败 → 30s 时间兜底后已放行（无崩溃）"
fi
echo "DONE runtime_startup pid=$PID installed_md5=$DEV_MD5"
