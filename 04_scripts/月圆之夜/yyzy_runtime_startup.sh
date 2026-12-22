#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
bash "$NIXIANG/04_scripts/_common/post_install_precheck.sh" --game 月圆之夜 --serial emulator-5554
