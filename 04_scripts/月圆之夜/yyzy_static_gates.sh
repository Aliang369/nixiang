#!/usr/bin/env bash
# 月圆之夜星光版出包静态门禁：Guard v2 verify + Manifest 标记 + 旧标记排查 + pre_install_gate。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="月圆之夜"
APK="$NIXIANG/08_output/月圆之夜/月圆之夜_1.6.30.5_vc415_yyzy-releaseSigned.apk"
BASE="$NIXIANG/02_apks/月圆之夜/月圆之夜_1.6.30.5_vc415_official.apk"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
[ -f "$BASE" ] || { echo "ERROR: missing $BASE" >&2; exit 1; }
python3 "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$NIXIANG/mod-menu/mod-menu-games/yyzy" --game-id yyzy --package com.ztgame.yyzy --release --apksigner "$NIXIANG_APKSIGNER"
python3 "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX
MAN="$NIXIANG/13_scratch/yyzy_stage/static_manifest.txt"
rm -f "$MAN"
"$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$APK" > "$MAN" 2>/dev/null || "$NIXIANG_BUILD_TOOLS/aapt2.exe" dump xmltree --file AndroidManifest.xml "$APK" > "$MAN"
grep -q "com.starry.magic.yyzy.YyzyInitProvider" "$MAN" || { echo "ERROR: provider missing" >&2; exit 1; }
grep -q "com.ztgame.ztgameframework.ZTApplication" "$MAN" || { echo "ERROR: official app missing" >&2; exit 1; }
grep -q "androidx.core.app.CoreComponentFactory" "$MAN" || { echo "ERROR: official factory missing" >&2; exit 1; }
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE"
printf '%s\n' "$(md5sum "$APK" | awk '{print $1}')" > "$SCRIPT_DIR/.static_gates_ok"
echo "STATIC_GATES_OK $APK"
