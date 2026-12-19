#!/usr/bin/env bash
# 流放地牢：只读拉取当前设备上的官方热更 JS 与版本清单，供版本/锚点核验。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
HOT_REMOTE="/data/user/0/com.lfdl.tap/files/gg-hot-update-loongcheer-native2-v3"
OUT="$NIXIANG/13_scratch/lfdl_hotupdate"
mkdir -p "$OUT/assets/main"
MSYS_NO_PATHCONV=1 adb -s "$SERIAL" shell "su -c 'rm -f /sdcard/Download/_dsh_pull_index.js'" >/dev/null 2>&1 || true
echo "== hot update tree =="
adb -s "$SERIAL" shell "su -c 'find $HOT_REMOTE -maxdepth 4 -type f | sort'" | tr -d '\r' | head -120
for rel in assets/main/index.js build-in.project.manifest config.project.manifest ui.project.manifest battle.project.manifest common.project.manifest; do
  dst="$OUT/$rel"
  mkdir -p "$(dirname "$dst")"
  WIN_DST="$(cygpath -m "$dst")"
  MSYS_NO_PATHCONV=1 bash "$NIXIANG/04_scripts/_common/dev_pull_root.sh" "$HOT_REMOTE/$rel" "$WIN_DST" --serial "$SERIAL"
  printf '%s  %s  %s\n' "$(wc -c < "$dst" | tr -d ' ')" "$(sha256sum "$dst" | awk '{print $1}')" "$rel"
done
