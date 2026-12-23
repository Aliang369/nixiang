#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ARSBD="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$ARSBD/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/arsbd_ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/src/Dobby/arm64-v8a" "$STAGE/obj" "$STAGE/libs"
cp "$ARSBD/native/ArsbdMod.cpp" "$ARSBD/native/Android.mk" "$ARSBD/native/Application.mk" "$STAGE/src/"
cp "$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/Dobby/dobby.h" "$STAGE/src/Dobby/"
cp "$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/Dobby/arm64-v8a/libdobby.a" "$STAGE/src/Dobby/arm64-v8a/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" \
  -j8
[ -f "$STAGE/libs/arm64-v8a/libarsbd_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$ARSBD/build/native/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libarsbd_hook.so" "$ARSBD/build/native/arm64-v8a/libarsbd_hook.so"
SO="$ARSBD/build/native/arm64-v8a/libarsbd_hook.so"
LC_ALL=C grep -aqF "[Arsbd]" "$SO" || { echo "ERROR: hook so missing [Arsbd]" >&2; exit 1; }
echo "[hook] done → $SO ($(wc -c < "$SO") B, md5 $(md5 -q "$SO"))"
