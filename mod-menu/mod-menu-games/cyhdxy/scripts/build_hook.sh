#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
CYHDXY="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$CYHDXY/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
DIAG="${CYHDXY_DIAG:-0}"
if [ "$DIAG" = "1" ]; then
  STAGE="$NIXIANG/13_scratch/cyhdxy/ndk-diag"
  OUTDIR="$CYHDXY/build/native-diag"
  EXTRA="STARRY_DIAG=1"
else
  STAGE="$NIXIANG/13_scratch/cyhdxy/ndk"
  OUTDIR="$CYHDXY/build/native"
  EXTRA=""
fi
rm -rf "$STAGE"
mkdir -p "$STAGE/src/Dobby/arm64-v8a" "$STAGE/obj" "$STAGE/libs"
cp "$CYHDXY/native/CyhdxyMod.cpp" "$CYHDXY/native/Android.mk" "$CYHDXY/native/Application.mk" "$STAGE/src/"
cp "$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/Dobby/dobby.h" "$STAGE/src/Dobby/"
cp "$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/Dobby/arm64-v8a/libdobby.a" "$STAGE/src/Dobby/arm64-v8a/"
w() { cygpath -m "$1"; }
if [ -n "$EXTRA" ]; then
  "$NDK_BUILD" -C "$(w "$STAGE/src")" \
    NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" "$EXTRA" -j8
else
  "$NDK_BUILD" -C "$(w "$STAGE/src")" \
    NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
fi
[ -f "$STAGE/libs/arm64-v8a/libcyhdxy_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$OUTDIR/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libcyhdxy_hook.so" "$OUTDIR/arm64-v8a/libcyhdxy_hook.so"
SO="$OUTDIR/arm64-v8a/libcyhdxy_hook.so"
LC_ALL=C grep -aqF "[Cyhdxy]" "$SO" || { echo "ERROR: hook so missing [Cyhdxy]" >&2; exit 1; }
echo "[hook] variant=$([ "$DIAG" = "1" ] && echo diag || echo release) -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"