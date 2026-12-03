#!/usr/bin/env bash
# ================================================================
#  zspms_feat_log.sh — 只看功能 so 的日志（TAG=ZSPMS，消息带 FV 版本前缀）
#
#  用法:
#    bash 04_scripts/战双帕弥什/zspms_feat_log.sh            # 实时跟踪（Ctrl-C 退出）
#    bash 04_scripts/战双帕弥什/zspms_feat_log.sh --dump 80  # 不打流，直接看最近 80 行
#    bash 04_scripts/战双帕弥什/zspms_feat_log.sh --clear    # 先清缓冲再跟
#    bash 04_scripts/战双帕弥什/zspms_feat_log.sh --all      # 连底座旧 ZSPMS 日志一起看
#
#  说明: 底座 libstarry_magic.so 与功能 so 共用 TAG=ZSPMS，靠消息里的 FVn| 区分版本。
#  bash 3.2 兼容
# ================================================================
# script-policy: {"purpose":"过滤热装载功能 so 的 logcat","inputs":"logcat","outputs":"ZSPMS/FV 行","boundary":"只读 logcat","evidence":"TAG ZSPMS + FV 前缀"}
set -uo pipefail

SERIAL="${ZSPMS_SERIAL:-emulator-5554}"
DUMP=""
CLEAR=0
ALL=0

while [ $# -gt 0 ]; do
  case "$1" in
    --dump) DUMP="${2:-100}"; shift 2 ;;
    --clear) CLEAR=1; shift ;;
    --all) ALL=1; shift ;;
    --serial) SERIAL="${2:-}"; shift 2 ;;
    -h|--help) sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "未知参数: $1" >&2; exit 2 ;;
  esac
done

[ "$CLEAR" = "1" ] && adb -s "$SERIAL" logcat -c

if [ "$ALL" = "1" ]; then FILTER="ZSPMS"; else FILTER="FV"; fi

if [ -n "$DUMP" ]; then
  adb -s "$SERIAL" logcat -d -s ZSPMS:I "*:S" | grep "$FILTER" | tail -"$DUMP"
else
  echo "# 跟踪 ZSPMS/${FILTER}（Ctrl-C 退出）"
  adb -s "$SERIAL" logcat -s ZSPMS:I "*:S" | grep --line-buffered "$FILTER"
fi
