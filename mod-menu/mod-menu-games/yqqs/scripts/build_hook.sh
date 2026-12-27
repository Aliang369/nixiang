#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YQQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YQQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/yqqs_ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp "$YQQS/native/YqqsMod.cpp" "$YQQS/native/Android.mk" "$YQQS/native/Application.mk" "$STAGE/src/"
cp -r "$YQQS/native/Unity" "$YQQS/native/xDL" "$YQQS/native/Includes" "$YQQS/native/Dobby" "$STAGE/src/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" \
  -j8
[ -f "$STAGE/libs/arm64-v8a/libyqqs_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$YQQS/build/native/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libyqqs_hook.so" "$YQQS/build/native/arm64-v8a/libyqqs_hook.so"
SO="$YQQS/build/native/arm64-v8a/libyqqs_hook.so"
LC_ALL=C grep -aqF "[Yqqs]" "$SO" || { echo "ERROR: hook so missing [Yqqs]" >&2; exit 1; }
echo "[hook] done -> $SO ($(wc -c < "$SO") B, md5 $(md5 -q "$SO"))"
