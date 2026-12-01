#!/usr/bin/env bash
# 遗弃之地 — 菜单框架 release dex 构建（ASCII 暂存，工作区内）
set -euo pipefail
SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
SRC="$NIXIANG/mod菜单/starry-mod-menu"
STAGE_ROOT="$NIXIANG/13_scratch/yqzd_stage"
STAGE="$STAGE_ROOT/menu"
OUT_APK="$STAGE_ROOT/menu-release.apk"

SDK="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
[ -d "$SDK/platforms" ] || { echo "ERROR: 找不到带 platforms/ 的 SDK: $SDK" >&2; exit 1; }

rm -rf "$STAGE"; mkdir -p "$STAGE"
cp -a "$SRC/app" "$SRC/gradle" "$SRC/gradlew" "$SRC/gradlew.bat" \
      "$SRC/settings.gradle" "$SRC/build.gradle" "$SRC/gradle.properties" "$STAGE"/
rm -f "$STAGE/local.properties"
export ANDROID_HOME="$SDK" ANDROID_SDK_ROOT="$SDK"
echo "[menu] ANDROID_HOME=$ANDROID_HOME"

cd "$STAGE"
sh gradlew assembleRelease --offline --no-daemon --console=plain \
  </dev/null > "$STAGE_ROOT/menu_build.log" 2>&1 \
  || { echo "ERROR: gradle 失败" >&2; tail -25 "$STAGE_ROOT/menu_build.log" >&2; exit 1; }

APK="$STAGE/app/build/outputs/apk/release/app-release.apk"
[ -f "$APK" ] || { echo "ERROR: 未产出 $APK" >&2; exit 1; }
cp -f "$APK" "$OUT_APK"
echo "── 产物: $OUT_APK"
unzip -l "$OUT_APK" | grep -E 'classes.*\.dex'
