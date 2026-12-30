#!/usr/bin/env bash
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
STAGE="$NIXIANG/13_scratch/gzlj_ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp "$GAME_DIR/native/GzljMod.cpp" "$GAME_DIR/native/GzljMod.h" "$GAME_DIR/native/MxyztUtil.cpp" "$GAME_DIR/native/Android.mk" "$GAME_DIR/native/Application.mk" "$STAGE/src/"
cp -r "$GAME_DIR/native/Unity" "$GAME_DIR/native/xDL" "$GAME_DIR/native/Includes" "$GAME_DIR/native/Dobby" "$STAGE/src/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" \
  -j8
for abi in arm64-v8a x86_64; do
  [ -f "$STAGE/libs/$abi/libgzlj_hook.so" ] || { echo "ERROR: hook so missing $abi" >&2; exit 1; }
  mkdir -p "$GAME_DIR/build/native/$abi"
  cp -f "$STAGE/libs/$abi/libgzlj_hook.so" "$GAME_DIR/build/native/$abi/libgzlj_hook.so"
  SO="$GAME_DIR/build/native/$abi/libgzlj_hook.so"
  LC_ALL=C grep -aqF "[Gzlj]" "$SO" || { echo "ERROR: hook so missing [Gzlj] $abi" >&2; exit 1; }
  echo "[hook] abi=$abi -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"
done
