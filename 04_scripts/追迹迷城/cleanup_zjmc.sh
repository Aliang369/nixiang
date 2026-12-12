#!/usr/bin/env bash
# 追迹迷城：收官清理。只删除本作可再生中间物和本次设备临时件。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="追迹迷城"
STATE_FILE="$SCRIPT_DIR/.device_serial"
SUMMARY="$SCRIPT_DIR/cleanup_summary.json"
ADB_BIN="${ADB_BIN:-adb}"
# Windows: 保持 adb 远端 POSIX 路径不被 Git Bash 改写
adb_run() { MSYS_NO_PATHCONV=1 "$ADB_BIN" "$@"; }

cd "$NIXIANG_ROOT"

[[ -d "02_apks/$GAME" ]] || { echo "错误: 缺少官方包目录 02_apks/$GAME" >&2; exit 1; }
[[ -d "08_output/$GAME" ]] || { echo "错误: 缺少正式包目录 08_output/$GAME" >&2; exit 1; }
# 中间物（03/06/07/09_test/13_scratch + gradle 目录）由 trash_paths.sh 统一隔离（可回滚、有清单）；
# 本脚本只兜底清理 /tmp 临时树与设备 /data/local/tmp 的两个明确临时件。

BEFORE_KB="$((du -sk 03_decompiled/$GAME 06_dumped/$GAME 07_patched/$GAME 2>/dev/null || true) | awk '{s+=$1} END {print s+0}')"
BEFORE_AT="$(date '+%Y-%m-%d %H:%M:%S')"

echo "==> 目录态（中间物应已被 trash_paths.sh 隔离）"
for d in "03_decompiled/$GAME" "06_dumped/$GAME" "07_patched/$GAME" "09_test/$GAME"; do
  [[ -e "$d" ]] && echo "  仍存在: $d" || echo "  已清空: $d"
done
[[ -d "02_apks/$GAME" ]] || { echo "错误: 02_apks 被误删" >&2; exit 1; }
[[ -d "08_output/$GAME" ]] || { echo "错误: 08_output 被误删" >&2; exit 1; }

find /tmp -maxdepth 1 -name 'zjmc_surgical.*' -print -exec rm -rf {} + 2>/dev/null || true
find /tmp -maxdepth 1 -name 'zjmc_manifest.*' -print -exec rm -f {} + 2>/dev/null || true

SERIAL=""
if [[ -f "$STATE_FILE" ]]; then
  SERIAL="$(tr -d '[:space:]' < "$STATE_FILE")"
fi
if [[ -n "$SERIAL" ]] && adb_run -s "$SERIAL" get-state >/dev/null 2>&1; then
  echo "==> 设备本次临时文件（只清理本次两个明确路径）"
  adb_run -s "$SERIAL" shell ls -1 /data/local/tmp 2>/dev/null | tr -d '\r' | grep -E '^zjmc_' || true
  adb_run -s "$SERIAL" shell rm -f /data/local/tmp/zjmc_surgical.apk /data/local/tmp/zjmc_official_base.apk || true
  adb_run -s "$SERIAL" shell ls -1 /data/local/tmp 2>/dev/null | tr -d '\r' | grep -E '^zjmc_' || true
else
  echo "设备不在线或无 serial；跳过设备临时件清理"
fi

AFTER_KB="$((du -sk 03_decompiled/$GAME 06_dumped/$GAME 07_patched/$GAME 2>/dev/null || true) | awk '{s+=$1} END {print s+0}')"
AFTER_AT="$(date '+%Y-%m-%d %H:%M:%S')"
python3 - "$SUMMARY" "$GAME" "$BEFORE_KB" "$AFTER_KB" "$BEFORE_AT" "$AFTER_AT" <<'PY'
import json
import sys
from pathlib import Path

out, game, before_kb, after_kb, before_at, after_at = sys.argv[1:]
data = {
    "game": game,
    "before_kb": int(before_kb),
    "after_kb": int(after_kb),
    "released_kb": max(0, int(before_kb) - int(after_kb)),
    "before_at": before_at,
    "after_at": after_at,
    "kept": [
        "02_apks/追迹迷城（官方底包，设备已换包后不可再取得）",
        "08_output/追迹迷城（唯一正式包）",
        "10_docs/追迹迷城（现行文档）",
        "mod菜单/starry-mod-menu/libs_zjmc（构建产物，验证器 F1 依赖，可重编）",
        "01_tools/starry_release.jks（签名密钥）",
    ],
    "removed_roots": [
        "03_decompiled/追迹迷城",
        "06_dumped/追迹迷城",
        "07_patched/追迹迷城",
        "09_test/追迹迷城",
        "13_scratch/zjmc_ndk",
    ],
}
Path(out).write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
PY

cat "$SUMMARY"
