#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
JFQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$JFQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
"${NIXIANG_PYTHON:-python}" "$JFQS/scripts/patch_jfqs_dex.py" \
  --base "$NIXIANG/02_apks/疾风骑士/疾风骑士_70.0.4_official.apk" \
  --work "$NIXIANG/13_scratch/jfqs_dex_patch" \
  --out "$JFQS/build/patched" \
  --java "$JAVA_BIN" \
  --baksmali "$NIXIANG/01_tools/smali/baksmali-fat.jar" \
  --smali "$NIXIANG/01_tools/smali/smali-fat.jar"
