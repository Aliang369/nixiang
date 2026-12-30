#!/usr/bin/env bash
set -euo pipefail
ROOT="${NIXIANG_ROOT:-/e/nixiang}"
source "$ROOT/04_scripts/_common/env.sh"
STARRY="$ROOT/mod菜单/starry-mod-menu"
export ANDROID_HOME="${ANDROID_HOME:-/c/Users/Administrator/AppData/Local/Android/Sdk}"
export JAVA_HOME="${NIXIANG_JAVA17:-${JAVA_HOME:-}}"
LOCAL="$STARRY/local.properties"
BACKUP="$STARRY/local.properties.mhdl-dj.bak"
restore(){ if [[ -f "$BACKUP" ]]; then mv -f "$BACKUP" "$LOCAL"; fi; }
trap restore EXIT
if [[ -f "$LOCAL" ]]; then mv -f "$LOCAL" "$BACKUP"; fi
cd "$STARRY"
./gradlew assembleRelease --console=plain
cp -f "$STARRY/app/build/outputs/apk/release/app-release.apk" "$ROOT/13_scratch/mhdl_dj_menu.apk"
echo "menu_apk=$ROOT/13_scratch/mhdl_dj_menu.apk"
