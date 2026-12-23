#!/usr/bin/env bash
# 生存33天：只读检查当前运行数据与热更候选目录。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
PKG="com.lgcb.scsst.sc33ttaptapwz37zgx3.dayssurvive"
adb -s "$SERIAL" get-state >/dev/null
run() { adb -s "$SERIAL" shell "su -c '$1'" | tr -d '\r'; }
echo "== process =="
adb -s "$SERIAL" shell "pidof $PKG || true" | tr -d '\r'
echo "== patch manifest =="
run "cat /data/user/0/$PKG/files/patch/mainRes.json 2>/dev/null" || true
echo "== patch files =="
run "find /data/user/0/$PKG/files/patch -maxdepth 6 -type f -printf '%s %p\n' 2>/dev/null | head -120" || true
