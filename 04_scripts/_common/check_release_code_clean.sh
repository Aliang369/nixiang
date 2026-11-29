#!/usr/bin/env bash
# ================================================================
#  check_release_code_clean.sh — 正式包「只保留在用代码」门禁
#
#  规则出处：AGENTS.md §6「正式包只保留在用代码」
#  做法：扫游戏玩法层源码（Games/<Xxx>Mod.cpp）里的诊断/测试残留标记，
#        命中即 FAIL，必须删干净再出正式包。
#
#  用法：
#    bash 04_scripts/_common/check_release_code_clean.sh --cpp <Games/XxxMod.cpp> [--cpp ...]
#    bash 04_scripts/_common/check_release_code_clean.sh --all
#  退出码：0=干净；1=有残留；2=用法错
# ================================================================
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GAMES_DIR="$ROOT/mod菜单/starry-mod-menu/app/src/main/jni/Games"
MARKERS='js_dump|eval_probe|STK [a-z]|HB wh=|PROBE_|__DIAG|diagProbe|heartbeat'

LIST=/tmp/release_clean_files.$$
: > "$LIST"
ALL=0
while [ $# -gt 0 ]; do
  case "$1" in
    --cpp) echo "$2" >> "$LIST"; shift 2 ;;
    --all) ALL=1; shift ;;
    -h|--help) sed -n "2,18p" "$0" | sed "s/^# \{0,1\}//"; exit 0 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done
if [ "$ALL" -eq 1 ]; then
  find "$GAMES_DIR" -maxdepth 1 -name "*.cpp" | sort >> "$LIST"
fi
if [ ! -s "$LIST" ]; then echo "用法: $0 --cpp <Games/XxxMod.cpp> | --all" >&2; exit 2; fi

FAIL=0
while IFS= read -r f; do
  [ -f "$f" ] || { echo "ERROR 文件不存在: $f" >&2; FAIL=1; continue; }
  hits="$(grep -nE "$MARKERS" "$f" || true)"
  if [ -n "$hits" ]; then
    echo "✗ 残留诊断/测试代码: $f"
    printf "%s\n" "$hits" | head -20 | sed "s/^/    /"
    FAIL=1
  else
    echo "✓ 干净: $(basename "$f")"
  fi
done < "$LIST"
rm -f "$LIST"

if [ "$FAIL" -ne 0 ]; then
  echo "── 正式包门禁：先删掉上面的诊断/测试代码，再出包（AGENTS.md §6）"
  exit 1
fi
echo "✓ 正式包代码干净"
