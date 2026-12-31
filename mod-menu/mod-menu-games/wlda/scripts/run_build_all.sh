#!/usr/bin/env bash
# 蔚蓝档案私有工程一键正式构建（Guard v2 每次重新随机 seed/12 层 + 自动登记 + 外科组装 + release verify）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
bash "$GAME_DIR/scripts/build_bootstrap.sh"
bash "$GAME_DIR/scripts/build_payload.sh"
bash "$GAME_DIR/scripts/pack_payload.sh"
bash "$GAME_DIR/scripts/assemble_wlda.sh"
