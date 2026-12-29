#!/usr/bin/env bash
# 境界刀鸣私服私有 native hook：JjdmsfMod.cpp（libgame.so Lua 5.4 注入，Dobby 静态链接，arm64-v8a + x86_64）。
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
STAGE="$NIXIANG/13_scratch/jjdmsf_ndk"
OUTDIR="$GAME_DIR/build/native"
LEGACY="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni"
[ -f "$LEGACY/Dobby/dobby.h" ] || { echo "ERROR: Dobby header missing" >&2; exit 1; }
for abi in arm64-v8a x86_64; do
  [ -f "$LEGACY/Dobby/$abi/libdobby.a" ] || { echo "ERROR: Dobby $abi lib missing" >&2; exit 1; }
done
rm -rf "$STAGE"
mkdir -p "$STAGE/src/Dobby/arm64-v8a" "$STAGE/src/Dobby/x86_64" "$STAGE/obj" "$STAGE/libs"
cp -R "$GAME_DIR/native/." "$STAGE/src/"
cp "$LEGACY/Dobby/dobby.h" "$STAGE/src/Dobby/"
cp "$LEGACY/Dobby/arm64-v8a/libdobby.a" "$STAGE/src/Dobby/arm64-v8a/"
cp "$LEGACY/Dobby/x86_64/libdobby.a" "$STAGE/src/Dobby/x86_64/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
for abi in arm64-v8a x86_64; do
  [ -f "$STAGE/libs/$abi/libjjdm_sf_hook.so" ] || { echo "ERROR: hook so missing $abi" >&2; exit 1; }
  mkdir -p "$OUTDIR/$abi"
  cp -f "$STAGE/libs/$abi/libjjdm_sf_hook.so" "$OUTDIR/$abi/libjjdm_sf_hook.so"
  SO="$OUTDIR/$abi/libjjdm_sf_hook.so"
  LC_ALL=C grep -aqF "[Jjdmsf]" "$SO" || { echo "ERROR: hook so missing [Jjdmsf] $abi" >&2; exit 1; }
  echo "[hook] variant=release abi=$abi -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"
done
