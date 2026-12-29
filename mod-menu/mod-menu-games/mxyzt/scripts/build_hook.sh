#!/usr/bin/env bash
# 冒险与征途（mxyzt）私有 native hook（HybridCLR 解释器入口 + 压帧桩，Dobby 静态链接）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MXYZT="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MXYZT/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[ -d "$NDK" ] || NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
DIAG="${MXYZT_DIAG:-0}"
if [ "$DIAG" = "1" ]; then
  STAGE="$NIXIANG/13_scratch/mxyzt_ndk_diag"
  OUTDIR="$MXYZT/build/native-diag"
else
  STAGE="$NIXIANG/13_scratch/mxyzt_ndk"
  OUTDIR="$MXYZT/build/native"
fi
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp -R "$MXYZT/native/." "$STAGE/src/"
w() { cygpath -m "$1"; }
if [ "$DIAG" = "1" ]; then
  "$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" MXYZT_GUNNER_DIAG=1 -j8
else
  "$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
fi
[ -f "$STAGE/libs/arm64-v8a/libmxyzt_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$OUTDIR/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libmxyzt_hook.so" "$OUTDIR/arm64-v8a/libmxyzt_hook.so"
SO="$OUTDIR/arm64-v8a/libmxyzt_hook.so"
LC_ALL=C grep -aqF "[mxyzt]" "$SO" || { echo "ERROR: hook so missing [mxyzt]" >&2; exit 1; }
echo "[hook] variant=$([ "$DIAG" = "1" ] && echo diag || echo release) -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"