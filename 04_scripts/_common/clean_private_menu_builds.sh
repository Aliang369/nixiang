#!/usr/bin/env bash
# 清理 mod-menu 单游戏私有工程的四个可再生构建缓存目录。
# 用法: bash 04_scripts/_common/clean_private_menu_builds.sh --game <game> [--apply]
# 默认 dry-run；--apply 通过 trash_paths.sh 隔离清理（显式路径，无通配符）。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
MODE="dry-run"
GAME=""

usage() {
  cat >&2 <<'EOF'
用法:
  bash 04_scripts/_common/clean_private_menu_builds.sh --game <game> [--apply]

清理目录（每个 mod-menu/mod-menu-games/{game} 私有工程）：
  build/  .gradle/  host/build/  host/.cxx/
默认 dry-run；--apply 走 trash_paths.sh 显式清理。源码与 08_output 正式包不动。
EOF
  exit 2
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --game) [[ $# -ge 2 ]] || usage; GAME="$2"; shift 2 ;;
    --apply) MODE="apply"; shift ;;
    --dry-run) MODE="dry-run"; shift ;;
    -h|--help) usage ;;
    *) usage ;;
  esac
done

[[ -n "$GAME" ]] || usage
case "$GAME" in
  */*|*..*|"") echo "ERROR: 非法 game 目录名: $GAME" >&2; exit 2 ;;
esac

BASE="$ROOT/mod-menu/mod-menu-games/$GAME"
[[ -d "$BASE" ]] || { echo "ERROR: 私有工程目录不存在: mod-menu/mod-menu-games/$GAME" >&2; exit 1; }

PATHS=()
for rel in build .gradle host/build host/.cxx; do
  if [[ -e "$BASE/$rel" ]]; then
    PATHS+=("mod-menu/mod-menu-games/$GAME/$rel")
  fi
done

if [[ ${#PATHS[@]} -eq 0 ]]; then
  echo "[private-menu-clean] 无可清理缓存: mod-menu/mod-menu-games/$GAME"
  exit 0
fi

ARGS=(--tag "private_menu_${GAME}_$(date +%Y%m%d_%H%M%S)")
for p in "${PATHS[@]}"; do
  ARGS+=(--path "$p")
done
if [[ "$MODE" = "apply" ]]; then
  ARGS+=(--apply)
fi

echo "[private-menu-clean] game=$GAME mode=$MODE paths=${#PATHS[@]}"
exec bash "$ROOT/04_scripts/_common/trash_paths.sh" "${ARGS[@]}"
