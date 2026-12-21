#!/usr/bin/env bash
# 疾风骑士 jfqs：新菜单启动取证（不是玩法测试）。只核对载荷验签、Guard 自检、hook 装载与悬浮球可见。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="emulator-5554"
PKG="com.emay.wxsy.topon"
STAMP="$(date '+%Y%m%d_%H%M%S')"
OUT="$NIXIANG/09_test/疾风骑士/runtime_${STAMP}"
mkdir -p "$OUT"
LOG="$OUT/logcat.txt"
adb -s "$SERIAL" shell am force-stop "$PKG" || true
adb -s "$SERIAL" logcat -c
adb -s "$SERIAL" logcat -v time > "$LOG" 2>&1 &
LPID=$!
trap 'kill $LPID 2>/dev/null || true' EXIT
adb -s "$SERIAL" shell am start -n "$PKG/com.mar.sdk.permission.MARPermissionActivity" > "$OUT/launch.log" 2>&1
ok=0
for i in $(seq 1 25); do
  sleep 2
  if grep -q 'payload: verified core=' "$LOG" 2>/dev/null && grep -q 'guard available=true core=' "$LOG" 2>/dev/null && grep -q 'payload: hook loaded' "$LOG" 2>/dev/null && grep -q 'payload: overlay init ok' "$LOG" 2>/dev/null && grep -q 'orbVis=0 parent=true' "$LOG" 2>/dev/null; then ok=1; break; fi
done
sleep 8
kill $LPID 2>/dev/null || true; wait $LPID 2>/dev/null || true; trap - EXIT
grep -E 'payload: (verify start|verified|extracted|hook loaded|resources loaded|overlay init ok)|guard available=|overlay host initialized|attached to com.mar.sdk.MarMainActivity|layout root=.*orbVis=0 parent=true' "$LOG" | tail -16
if [ "$ok" -ne 1 ]; then echo 'FAIL: startup markers incomplete'; echo "evidence=$OUT"; exit 1; fi
if grep -Eq 'payload denied|FATAL EXCEPTION|Fatal signal|ANR in com.emay.wxsy.topon' "$LOG"; then echo 'FAIL: denial/crash marker present'; echo "evidence=$OUT"; exit 1; fi
echo 'PASS_STARTUP_TO_HUMAN: payload verified + Guard available/self-test ok + hook loaded + overlay attached/visible; no denial/crash in window'
echo "evidence=$OUT"
