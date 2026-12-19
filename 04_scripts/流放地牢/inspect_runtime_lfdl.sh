#!/usr/bin/env bash
# 流放地牢：只读检查当前运行数据与热更候选目录。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
PKG="com.lfdl.tap"
adb -s "$SERIAL" get-state >/dev/null
run() { adb -s "$SERIAL" shell "su -c '$1'" | tr -d '\r'; }
echo "== process =="
adb -s "$SERIAL" shell "pidof $PKG || true" | tr -d '\r'
for d in "/data/user/0/$PKG" "/sdcard/Android/data/$PKG" "/storage/emulated/0/Android/data/$PKG"; do
  echo "== $d =="
  run "ls -la '$d' 2>/dev/null" || true
  echo "-- files (depth<=5) --"
  run "find '$d' -maxdepth 5 -type f 2>/dev/null | head -160" || true
done
