#!/usr/bin/env bash
# ================================================================
# 保卫萝卜2 启动观察 — install 之后的可逆启动检查（不是功能验收）
# 成功 → 写 .launch_ok；启动即崩 → 打印 logcat / exit-info 证据并 exit 1。
# ================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
PKG="com.carrot.iceworld"
ACTIVITY="com.carrot.iceworld.Agreement"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
LAUNCH_OK="$SCRIPT_DIR/.launch_ok"
SHOT_DIR="$NIXIANG/10_docs/保卫萝卜2/evidence_20261220"
SHOT="$SHOT_DIR/launch_screen.png"

[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}（先跑 device_ready）" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r' | grep -qx device || { echo "ERROR: 设备 $SERIAL 不在线" >&2; exit 1; }
rm -f "$LAUNCH_OK"

adb -s "$SERIAL" shell am force-stop "$PKG" >/dev/null 2>&1 || true
adb -s "$SERIAL" logcat -c >/dev/null 2>&1 || true
START_OUT="$(adb -s "$SERIAL" shell am start -W -n "$PKG/$ACTIVITY" 2>&1 | tr -d '\r')"
printf '%s\n' "$START_OUT" | tail -5
printf '%s' "$START_OUT" | grep -q 'Status: ok' || { echo "ERROR: am start 未成功" >&2; exit 1; }
sleep 8
PID="$(adb -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | tr -s ' ' | cut -d' ' -f1 || true)"
if [ -z "$PID" ]; then
  echo "[launch] ERROR: 启动 8s 后进程不在（启动即退）" >&2
  echo "[launch] logcat 崩溃行:" >&2
  adb -s "$SERIAL" logcat -d -t 4000 | grep -E 'FATAL EXCEPTION|Fatal signal|SIGBUS|SIGSEGV|ANR in ' | tail -20 >&2 || true
  echo "[launch] exit-info:" >&2
  adb -s "$SERIAL" shell dumpsys activity exit-info "$PKG" | head -30 >&2 || true
  exit 1
fi
echo "[launch] pid=$PID"
FOCUS="$(adb -s "$SERIAL" shell 'dumpsys activity activities | grep -E "topResumedActivity|mResumedActivity" | head -2' | tr -d '\r')"
printf '%s\n' "$FOCUS" | head -2
printf '%s' "$FOCUS" | grep -q "$PKG" || { echo "ERROR: 前台焦点不是 $PKG" >&2; exit 1; }
CRASH="$(adb -s "$SERIAL" logcat -d -t 4000 | grep -E 'FATAL EXCEPTION|Fatal signal|ANR in ' | grep -E "$PKG| $PID " || true)"
if [ -n "$CRASH" ]; then
  printf '%s\n' "$CRASH" | tail -5 >&2
  echo "ERROR: 启动窗口内命中崩溃/ANR" >&2
  exit 1
fi

mkdir -p "$SHOT_DIR"
adb -s "$SERIAL" exec-out screencap -p > "$SHOT"
SHOT_SIZE="$(wc -c < "$SHOT" | tr -d ' ')"
[ "$SHOT_SIZE" -gt 10000 ] || { echo "ERROR: 截图过小: $SHOT_SIZE B" >&2; exit 1; }
echo "[launch] screenshot=$SHOT ($SHOT_SIZE B)"

sleep 5
PID2="$(adb -s "$SERIAL" shell pidof "$PKG" | tr -d '\r' | tr -s ' ' | cut -d' ' -f1 || true)"
[ -n "$PID2" ] || { echo "ERROR: 空转 5s 后进程消失" >&2; exit 1; }
echo "[launch] still alive pid=$PID2"
printf 'pid=%s\nlaunched_at=%s\n' "$PID2" "$(date '+%Y-%m-%d %H:%M:%S')" > "$LAUNCH_OK"
echo "[launch] OK"
