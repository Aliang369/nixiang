#!/usr/bin/env bash
# 旷野征途 kyzt：新菜单启动取证（不是玩法测试）。只核对载荷验签、Guard 自检、hook 装载、更新免疫 hook 与悬浮球挂载。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="${KYZT_SERIAL:-emulator-5558}"
PKG="com.xf.kyzt"
STAMP="$(date '+%Y%m%d_%H%M%S')"
OUT="$NIXIANG/13_scratch/kyzt58/runtime_${STAMP}"
mkdir -p "$OUT"
LOG="$OUT/logcat.txt"
adb -s "$SERIAL" shell am force-stop "$PKG" || true
adb -s "$SERIAL" logcat -c
adb -s "$SERIAL" logcat -v time > "$LOG" 2>&1 &
LPID=$!
trap 'kill $LPID 2>/dev/null || true' EXIT
adb -s "$SERIAL" shell am start -n "$PKG/com.xiefeng.game2d.PrivacyActivity" > "$OUT/launch.log" 2>&1
ok=0
for i in $(seq 1 75); do
  sleep 2
  if grep -q 'payload: verified core=' "$LOG" 2>/dev/null && grep -q 'guard available=true core=' "$LOG" 2>/dev/null && grep -q 'payload: hook loaded' "$LOG" 2>/dev/null && grep -q 'payload: overlay init ok' "$LOG" 2>/dev/null && grep -q 'attached to ' "$LOG" 2>/dev/null && grep -q 'worker: il2cpp attached' "$LOG" 2>/dev/null; then ok=1; break; fi
done
sleep 4
kill $LPID 2>/dev/null || true; wait $LPID 2>/dev/null || true; trap - EXIT
grep -E 'payload: (verify start|verified|extracted|hook loaded|resources loaded|overlay init ok)|guard available=|overlay host initialized|attached to |layout root=|update-immunity|\[KYZT\] (lib version probe|verprobe|integrity|slot addrs)|StarrySigKiller' "$LOG" | tail -30 || true
if [ "$ok" -ne 1 ]; then echo 'FAIL: startup markers incomplete'; echo "evidence=$OUT"; exit 1; fi
PID="$(adb -s "$SERIAL" shell pidof com.xf.kyzt 2>/dev/null | tr -d '\r' | tr -d ' ')"
if [ -z "$PID" ]; then echo 'FAIL: process not alive after startup window'; echo "evidence=$OUT"; exit 1; fi
if grep -Eq 'payload denied|FATAL EXCEPTION|Fatal signal|ANR in com.xf.kyzt|signal 11 \(SIGSEGV\)|signal 6 \(SIGABRT\)|has died|arm backtrace|Forwarding signal' "$LOG"; then echo 'FAIL: denial/crash marker present'; echo "evidence=$OUT"; exit 1; fi
echo 'PASS_STARTUP_TO_HUMAN: payload verified + Guard available/self-test ok + hook loaded + overlay attached; no denial/crash in window'
echo "evidence=$OUT"
