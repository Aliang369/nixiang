#!/usr/bin/env bash
# 生存33天：只读拉取当前官方热更清单与主脚本作为分析输入。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
PKG="com.lgcb.scsst.sc33ttaptapwz37zgx3.dayssurvive"
OUT="$NIXIANG/13_scratch/sc33_hotupdate"
mkdir -p "$OUT"
for REL in files/patch/mainRes.json files/patch/mainRes/assets/main/index.jsc; do
  SRC="/data/user/0/$PKG/$REL"
  DST="$OUT/$(basename "$REL")"
  DST_ARG="$(cygpath -m "$DST")"
  bash "$NIXIANG/04_scripts/_common/dev_pull_root.sh" "$SRC" "$DST_ARG" --serial "$SERIAL"
done
adb -s "$SERIAL" shell "su -c 'find /data/user/0/$PKG/files/patch -maxdepth 6 -type f -printf \"%s %p\\n\"'" | tr -d '\r' > "$OUT/device_files.txt"
echo "[hot] mainRes=$(cat "$OUT/mainRes.json")"
for f in mainRes.json index.jsc; do
  echo "[hot] $f size=$(wc -c < "$OUT/$f" | tr -d ' ') sha256=$(sha256sum "$OUT/$f" | awk '{print $1}')"
done
