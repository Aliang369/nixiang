#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YSZX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YSZX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/yszx_ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/src/Dobby/arm64-v8a" "$STAGE/src/Includes" "$STAGE/obj" "$STAGE/libs"
cp "$YSZX/native/YszxMod.cpp" "$YSZX/native/YszxPatchJs.h" "$YSZX/native/YsxzSecShell.cpp" "$YSZX/native/YsxzSecShell.h" "$YSZX/native/YsxzExitTrace.cpp" "$YSZX/native/YsxzExitTrace.h" "$YSZX/native/YszxEarly.cpp" "$YSZX/native/Android.mk" "$YSZX/native/Application.mk" "$STAGE/src/"
cp "$YSZX/native/Includes/Logger.h" "$STAGE/src/Includes/"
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
[ -f "$STAGE/libs/arm64-v8a/libyszx_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
[ -f "$STAGE/libs/arm64-v8a/libyszx_early.so" ] || { echo "ERROR: early so missing" >&2; exit 1; }
mkdir -p "$YSZX/build/native/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libyszx_hook.so" "$STAGE/libs/arm64-v8a/libyszx_early.so" "$YSZX/build/native/arm64-v8a/"
SO="$YSZX/build/native/arm64-v8a/libyszx_hook.so"
LC_ALL=C grep -aqF "[Yszx]" "$SO" || { echo "ERROR: hook so missing [Yszx]" >&2; exit 1; }
echo "[hook] done -> $SO ($(wc -c < "$SO") B, md5 $(md5 -q "$SO"))"
echo "[early] done -> $YSZX/build/native/arm64-v8a/libyszx_early.so ($(wc -c < "$YSZX/build/native/arm64-v8a/libyszx_early.so") B)"
