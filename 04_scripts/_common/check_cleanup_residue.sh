#!/usr/bin/env bash
# ================================================================
#  check_cleanup_residue.sh — 13_scratch 下英文子目录「收尾零保留」机器检查
#
#  用法:
#    bash 04_scripts/_common/check_cleanup_residue.sh               # 查 13_scratch 全部子目录
#    bash 04_scripts/_common/check_cleanup_residue.sh --game <英文目录名>
#
#  退出码: 0=无红线（可能有 WARN）；1=存在已交付游戏的残留
#
#  判据:
#    * 落点 = 13_scratch/（旧目录 03_decompiled/05_ida/06_dumped/07_patched/09_logs/09_test 已取消）
#    * 13_scratch 下除 README.md / .DS_Store / _index.md 外的一级条目即「残留」
#    * 一级条目应为英文文件夹（游戏名拼音/包名英文，如 ppkdc2），不搞映射表；
#      一级条目是文件（根下散落）→ WARN
#    * 只报不改：清理仍走 trash_paths.sh（显式路径 + dry-run 复核）。
# ================================================================
set -uo pipefail

cd "$(dirname "$0")/../.." || exit 2

PLACES="13_scratch"
ONLY_GAME=""
if [ "${1:-}" = "--game" ]; then
  ONLY_GAME="${2:?--game 需要英文目录名}"
fi

fail=0
warn=0
checked=0

printf '════ 13_scratch 子目录零保留检查 ════\n'
for d in $PLACES; do
  [ -d "$d" ] || continue
  while IFS= read -r entry; do
    [ -n "$entry" ] || continue
    base=$(basename "$entry")
    case "$base" in README.md|.DS_Store|_index.md) continue ;; esac
    kind=dir
    name="$base"
    if [ ! -d "$entry" ]; then
      kind=file
      name="(根下散落)"
    fi
    if [ -n "$ONLY_GAME" ] && { [ "$kind" = "file" ] || [ "$name" != "$ONLY_GAME" ]; }; then
      continue
    fi
    checked=$((checked+1))
    size=$(du -sh "$entry" 2>/dev/null | cut -f1)
    if [ "$kind" = "file" ]; then
      printf '  · WARN  %-46s %6s  根下散落文件，不属于任何游戏目录\n' "$entry" "$size"
      warn=$((warn+1))
      continue
    fi
    case "$name" in
      *[!A-Za-z0-9._-]*)
        printf '  · WARN  %-46s %6s  目录名不是英文（建议用游戏名拼音/包名英文，如 ppkdc2）\n' "$entry" "$size"
        warn=$((warn+1))
        ;;
      *)
        printf '  ✗ FAIL  %-46s %6s  13_scratch 残留（收尾应整目录清空）\n' "$entry" "$size"
        fail=$((fail+1))
        ;;
    esac
  done < <(find "$d" -mindepth 1 -maxdepth 1 2>/dev/null | sort)
done

if [ "$checked" -eq 0 ]; then
  printf '  ✓ 13_scratch 零残留（README 除外）\n'
fi
printf '结论：检查 %d 项 · FAIL %d · WARN %d\n' "$checked" "$fail" "$warn"
[ "$fail" -gt 0 ] && exit 1
exit 0
