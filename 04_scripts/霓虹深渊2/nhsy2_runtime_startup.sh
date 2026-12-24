#!/usr/bin/env bash
# 霓虹深渊2 vc1042：新菜单启动取证（不是玩法测试）。核对 Guard 校验、GuardRuntime 自检、hook 装载、悬浮球挂载。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
PKG="com.veewo.neonabyss2"
STAMP="$(date '+%Y%m%d_%H%M%S')"
OUT="$NIXIANG/09_test/霓虹深渊2/runtime_${STAMP}"
mkdir -p "$OUT"
LOG="$OUT/logcat.txt"
OK="$SCRIPT_DIR/.runtime_startup_ok"
rm -f "$OK"
adb -s "$SERIAL" shell am force-stop "$PKG" || true
adb -s "$SERIAL" logcat -c
adb -s "$SERIAL" logcat -v time > "$LOG" 2>&1 &
LPID=$!
trap 'kill $LPID 2>/dev/null || true' EXIT
adb -s "$SERIAL" shell am start -n "$PKG/$PKG.PrivacyActivity" > "$OUT/launch.log" 2>&1
ok=0
for i in $(seq 1 40); do
  sleep 2
  if grep -q 'payload: verified core=' "$LOG" 2>/dev/null && grep -q 'guard available=true core=' "$LOG" 2>/dev/null && grep -q 'payload: hook loaded' "$LOG" 2>/dev/null && grep -q 'payload: overlay init ok' "$LOG" 2>/dev/null && grep -q 'attached to ' "$LOG" 2>/dev/null; then ok=1; break; fi
done
sleep 3
kill $LPID 2>/dev/null || true; wait $LPID 2>/dev/null || true; trap - EXIT
grep -E 'payload: (verify start|verified|extracted|hook loaded|resources loaded|overlay init ok)|guard available=|overlay host initialized|attached to |signature killer installed|layout root=|hook so loaded' "$LOG" | tail -30 || true
if [ "$ok" -ne 1 ]; then echo 'FAIL: startup markers incomplete'; echo "evidence=$OUT"; exit 1; fi
PID="$(adb -s "$SERIAL" shell pidof "$PKG" 2>/dev/null | tr -d '\r' | tr -d ' ')"
if [ -z "$PID" ]; then echo 'FAIL: process not alive after startup window'; echo "evidence=$OUT"; exit 1; fi
if grep -Eq 'payload denied|FATAL EXCEPTION|Fatal signal|ANR in com.veewo.neonabyss2|signal 11 \(SIGSEGV\)|signal 6 \(SIGABRT\)|has died' "$LOG"; then echo 'FAIL: denial/crash marker present'; echo "evidence=$OUT"; exit 1; fi
CORE="$(grep -o 'payload: verified core=[^ ]*' "$LOG" | tail -1 | cut -d= -f2)"
printf '%s %s %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$CORE" "$OUT" > "$OK"
echo 'PASS_STARTUP_TO_HUMAN: Guard verified + GuardRuntime available + hook so loaded + overlay attached; no denial/crash in window'
echo "evidence=$OUT"
