#!/usr/bin/env bash
# 现代战舰 — xdzj 私有签名兼容 dex（MT KillerApplication193，仅进程内 PackageInfo.CREATOR 回灌）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
XDZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$XDZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
"${NIXIANG_PYTHON:-python}" "$XDZJ/scripts/build_killer.py" \
  --java "$(cygpath -m "$JAVA_BIN" 2>/dev/null || printf '%s' "$JAVA_BIN")" \
  --out "$XDZJ/build/killer/killer.dex"
