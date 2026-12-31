#!/usr/bin/env bash
# 绿梦 1.2.4 lmskzs：新菜单启动取证（只读 logcat/proc/root 文件；不自动化点屏、不做玩法测试）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="${LMSKZS_SERIAL:-$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial" 2>/dev/null || true)}"
SERIAL="${SERIAL:-emulator-5558}"
PKG="com.zhuziplay.lvmengnew.op"
STAMP="$(date '+%Y%m%d_%H%M%S')"
OUT="$NIXIANG/13_scratch/绿梦/runtime_${STAMP}"
mkdir -p "$OUT"
LOG="$OUT/logcat.txt"
adb -s "$SERIAL" shell am force-stop "$PKG" || true
adb -s "$SERIAL" logcat -c
adb -s "$SERIAL" logcat -v time > "$LOG" 2>&1 &
LPID=$!
trap 'kill $LPID 2>/dev/null || true' EXIT
adb -s "$SERIAL" shell am start -n "$PKG/com.bamboo.game.SplashActivity" > "$OUT/launch.log" 2>&1
ok=0
for i in $(seq 1 90); do
  sleep 2
  if grep -q 'payload: verified core=' "$LOG" 2>/dev/null && grep -q 'guard available=true core=' "$LOG" 2>/dev/null && grep -q 'payload: hook loaded' "$LOG" 2>/dev/null && grep -q 'payload: overlay init ok' "$LOG" 2>/dev/null && grep -q 'attached to ' "$LOG" 2>/dev/null; then ok=1; break; fi
done
sleep 3
kill $LPID 2>/dev/null || true; wait $LPID 2>/dev/null || true; trap - EXIT
grep -E 'payload: (verify start|verified|extracted|hook loaded|resources loaded|overlay init ok)|guard available=|overlay host initialized|attached to |layout root=|\[LMSKZS\]|\[cage\]|\[fgspoof\]|StarryLvmeng' "$LOG" | tail -40 || true
if [ "$ok" -ne 1 ]; then echo 'FAIL: startup markers incomplete'; echo "evidence=$OUT"; exit 1; fi
PID="$(adb -s "$SERIAL" shell pidof "$PKG" 2>/dev/null | tr -d '\r' | tr -d ' ')"
if [ -z "$PID" ]; then echo 'FAIL: process not alive after startup window'; echo "evidence=$OUT"; exit 1; fi
if grep -Eq 'payload denied|FATAL EXCEPTION|ANR in com.zhuziplay.lvmengnew.op|Fatal signal (4|5|6|7|8|11) ' "$LOG"; then echo 'FAIL: denial/crash marker present'; echo "evidence=$OUT"; exit 1; fi
echo "pid=$PID"
echo '--- guard cache files (ciphertext) ---'
adb -s "$SERIAL" shell "su -c 'ls -la /data/data/$PKG/files/guard 2>/dev/null || echo no-guard-dir'" || true
echo 'PASS_STARTUP_TO_HUMAN: payload verified + Guard available/self-test ok + hook loaded + overlay attached; no denial/crash in window'
echo "evidence=$OUT"
