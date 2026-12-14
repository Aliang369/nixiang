#!/usr/bin/env bash
# ================================================================
#  logtriage.sh — 设备日志摘要器（只读 logcat，按 tag/关键字切片并截断超长行）
#
#  用法:
#    bash 04_scripts/_common/logtriage.sh [--serial <S>] [--tag Tag:V ...] \
#         [--pattern '<ERE>'] [--lines N] [--clamp N] [--out <file>]
#  说明:
#    - 不传 --tag 时默认 tag：StarryMagic StarryTrace Mod_Menu MenuService
#    - 只保留命中行；单行超过 --clamp 字符截断，避免系统长行淹没信号
#    - 崩溃哨兵（FATAL EXCEPTION/Fatal signal/SIGSEGV/SIGABRT/ANR）始终保留
#  退出码: 0=有命中；1=无命中；2=用法/设备错误
# ================================================================
set -uo pipefail

SERIAL=""
TAGS=()
PATTERN=""
LINES=4000
CLAMP=300
OUT=""

usage() { sed -n '3,13p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-2}"; }

while [ $# -gt 0 ]; do
  case "$1" in
    --serial) SERIAL="${2:-}"; shift 2 ;;
    --tag) TAGS=("${TAGS[@]+"${TAGS[@]}"}" "${2:-}"); shift 2 ;;
    --pattern) PATTERN="${2:-}"; shift 2 ;;
    --lines) LINES="${2:-}"; shift 2 ;;
    --clamp) CLAMP="${2:-}"; shift 2 ;;
    --out) OUT="${2:-}"; shift 2 ;;
    -h|--help) usage 0 ;;
    *) echo "未知参数: $1" >&2; usage ;;
  esac
done

command -v adb >/dev/null 2>&1 || { echo "[logtriage] 无 adb" >&2; exit 2; }
if [ -z "$SERIAL" ] && [ -n "${ANDROID_SERIAL:-}" ]; then SERIAL="$ANDROID_SERIAL"; fi
if [ -z "$SERIAL" ]; then
  SERIAL="$(adb devices | awk 'NR>1 && $2=="device"{print $1; exit}')"
fi
[ -n "$SERIAL" ] || { echo "[logtriage] 无在线设备" >&2; exit 2; }

if [ "${#TAGS[@]}" -eq 0 ]; then
  TAGS=(StarryMagic:V StarryTrace:V Mod_Menu:V MenuService:V)
fi

TMP="$(mktemp "${TMPDIR:-/tmp}/logtriage.XXXXXX")" || exit 2
trap 'rm -f "$TMP" "$TMP.raw"' EXIT

adb -s "$SERIAL" logcat -d -t "$LINES" 2>/dev/null | LC_ALL=C tr -d '\r' >"$TMP.raw" || true

RE="FATAL EXCEPTION|Fatal signal|SIGSEGV|SIGABRT|ANR in|beginning of crash"
for t in "${TAGS[@]}"; do
  name="${t%%:*}"
  if [ -n "$name" ]; then
    RE="$RE|(^| )$name[[:space:]]*[:(]"
  fi
done
if [ -n "$PATTERN" ]; then RE="$RE|$PATTERN"; fi

awk -v re="$RE" -v clamp="$CLAMP" '
  BEGIN { crash = "FATAL EXCEPTION|Fatal signal|SIGSEGV|SIGABRT|ANR in" }
  $0 ~ re {
    line = $0
    if (line ~ crash) {
      if (length(line) > 1000) line = substr(line, 1, 1000) " …[截断]"
    } else if (clamp > 0 && length(line) > clamp) {
      line = substr(line, 1, clamp) " …[截断]"
    }
    print line
  }
' "$TMP.raw" >"$TMP"

N="$(grep -c . "$TMP" 2>/dev/null || true)"
if [ -n "$OUT" ]; then
  mkdir -p "$(dirname "$OUT")"
  cat "$TMP" >"$OUT"
fi
echo "[logtriage] serial=$SERIAL lines=$LINES matched=${N:-0}"
if [ "${N:-0}" -gt 0 ]; then
  CH="$(grep -cE 'FATAL EXCEPTION|Fatal signal|SIGSEGV|SIGABRT|ANR in' "$TMP" 2>/dev/null || true)"
  echo "[logtriage] crash_hits=${CH:-0}"
  if [ -z "$OUT" ]; then
    tail -n 80 "$TMP"
  else
    echo "[logtriage] out=$OUT"
  fi
  exit 0
fi
exit 1
