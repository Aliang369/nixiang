#!/usr/bin/env bash
# check_win_compat.sh — 扫描脚本里未豁免的 mac 专有写法（win 上会崩/静默降级）
#
# 豁免（不算命中，已由双机机制兜底）：
#   /Users/aliang/Documents/nixiang   -> junction 垫片
#   md5 -q / stat -f / shasum -a      -> ~/.nx_shims.sh 垫片
# 检测 mac 专用 SDK、JDK、brew、NDK 路径和 BSD sed 空后缀。
#
# 用法：--all 全仓 / <文件...> 指定文件；退出码 0=干净 1=有命中 2=检查未完成
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
[ -n "${NIXIANG_ROOT:-}" ] && ROOT="$NIXIANG_ROOT"

if [ "${1:-}" = "--all" ]; then
  shopt -s nullglob
  set -- "$ROOT"/04_scripts/*/*.sh "$ROOT"/mod菜单/*/scripts/*.sh
fi
[ "$#" -gt 0 ] || { echo "没有待检文件" >&2; exit 2; }
# 使用等价字符类，允许检查器本身也参加扫描。
pattern='\$HOME/Library/Android/[s]dk|/usr/libexec/[j]ava_home|/opt/[h]omebrew|darwin-[x]86_64'
rc=0
HITS="$(grep -nHE -e "$pattern" -e "sed -[i] ''" -- "$@")" || rc=$?
[ "$rc" -le 1 ] || exit 2

if [ -n "$HITS" ]; then
  printf '%s\n' "$HITS"
  echo "win-compat-hits=$(printf '%s\n' "$HITS" | wc -l | tr -d ' ')"
  exit 1
fi
echo "win-compat-hits=0"
exit 0
