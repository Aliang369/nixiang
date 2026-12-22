#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PPKDC2="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$PPKDC2/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/ppkdc2_ndk_build"
OLD="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni"
rm -rf "$STAGE"
mkdir -p "$STAGE/src/Dobby/arm64-v8a" "$STAGE/obj" "$STAGE/libs"
cp "$PPKDC2/native/Ppkdc2Mod.cpp" "$PPKDC2/native/Android.mk" "$PPKDC2/native/Application.mk" "$STAGE/src/"
cp -r "$OLD/Includes" "$OLD/Unity" "$OLD/xDL" "$OLD/KittyMemory" "$STAGE/src/"
cp "$OLD/Dobby/dobby.h" "$STAGE/src/Dobby/"
cp "$OLD/Dobby/arm64-v8a/libdobby.a" "$STAGE/src/Dobby/arm64-v8a/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" \
  -j8
[ -f "$STAGE/libs/arm64-v8a/libppkdc2_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$PPKDC2/build/native/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libppkdc2_hook.so" "$PPKDC2/build/native/arm64-v8a/libppkdc2_hook.so"
SO="$PPKDC2/build/native/arm64-v8a/libppkdc2_hook.so"
LC_ALL=C grep -aqF "[Ppkdc2]" "$SO" || { echo "ERROR: hook so missing [Ppkdc2]" >&2; exit 1; }
echo "[hook] done → $SO ($(wc -c < "$SO") B, md5 $(md5 -q "$SO"))"