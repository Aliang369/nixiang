#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ZHMR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$ZHMR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[ -d "$NDK" ] || NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/zhmr_390_ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/obj" "$STAGE/libs"
cp -R "$ZHMR/native/." "$STAGE/src/"
rm -f "$STAGE/src/Android.mk.orig"


w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" \
  -j8
[ -f "$STAGE/libs/arm64-v8a/libzhmr_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$ZHMR/build/native/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libzhmr_hook.so" "$ZHMR/build/native/arm64-v8a/libzhmr_hook.so"
SO="$ZHMR/build/native/arm64-v8a/libzhmr_hook.so"
LC_ALL=C grep -aqF "com/starry/magic/zhmr/ZhmrHooks" "$SO" || { echo "ERROR: hook so missing ZhmrHooks class" >&2; exit 1; }
LC_ALL=C grep -aqF "nativeSync" "$SO" || { echo "ERROR: hook so missing nativeSync" >&2; exit 1; }
LC_ALL=C grep -aqF "JNI_OnLoad" "$SO" || { echo "ERROR: hook so missing JNI_OnLoad" >&2; exit 1; }
echo "[hook] done -> $SO ($(wc -c < "$SO") B)"