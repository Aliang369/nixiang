#!/usr/bin/env bash
# 魂坠深境私有 native hook：HzsjMod.cpp（IL2CPP 运行时按名解析直写，Dobby 静态链接）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
HZSJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$HZSJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[ -d "$NDK" ] || NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/hzsj_ndk"
OUTDIR="$HZSJ/build/native"
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp -R "$HZSJ/native/." "$STAGE/src/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
[ -f "$STAGE/libs/arm64-v8a/libhzsj_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$OUTDIR/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/libhzsj_hook.so" "$OUTDIR/arm64-v8a/libhzsj_hook.so"
SO="$OUTDIR/arm64-v8a/libhzsj_hook.so"
LC_ALL=C grep -aqF "[Hzsj]" "$SO" || { echo "ERROR: hook so missing [Hzsj]" >&2; exit 1; }
echo "[hook] release -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"
