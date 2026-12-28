#!/usr/bin/env bash
# 境界刀鸣九游私有 native hook：JjdmMod.cpp（libgame.so Lua 5.4 注入，Dobby 静态链接，arm64-v8a）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[ -d "$NDK" ] || NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/jjdm9y_ndk"
OUTDIR="$GAME_DIR/build/native"
LEGACY="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni"
[ -f "$LEGACY/Dobby/dobby.h" ] || { echo "ERROR: Dobby header missing" >&2; exit 1; }
[ -f "$LEGACY/Dobby/arm64-v8a/libdobby.a" ] || { echo "ERROR: Dobby arm64 lib missing" >&2; exit 1; }
rm -rf "$STAGE"
mkdir -p "$STAGE/src/Dobby/arm64-v8a" "$STAGE/obj" "$STAGE/libs"
cp -R "$GAME_DIR/native/." "$STAGE/src/"
cp "$LEGACY/Dobby/dobby.h" "$STAGE/src/Dobby/"
cp "$LEGACY/Dobby/arm64-v8a/libdobby.a" "$STAGE/src/Dobby/arm64-v8a/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
[ -f "$STAGE/libs/arm64-v8a/libjjdm_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$OUTDIR/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libjjdm_hook.so" "$OUTDIR/arm64-v8a/libjjdm_hook.so"
SO="$OUTDIR/arm64-v8a/libjjdm_hook.so"
LC_ALL=C grep -aqF "[Jjdm]" "$SO" || { echo "ERROR: hook so missing [Jjdm]" >&2; exit 1; }
echo "[hook] variant=release -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"
