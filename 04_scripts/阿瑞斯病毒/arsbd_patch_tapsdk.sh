#!/usr/bin/env bash
# 阿瑞斯病毒：对官方 classes3.dex 应用 TapSDK 4.10.7 改包法静态补丁（不改官方原包）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
"${NIXIANG_PYTHON:-python}" "$SCRIPT_DIR/arsbd_patch_tapsdk.py"
