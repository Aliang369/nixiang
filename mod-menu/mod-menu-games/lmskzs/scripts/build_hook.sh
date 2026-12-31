#!/usr/bin/env bash
# 绿梦私有 native hook：liblmskzs_hook.so（旧 1.1.4 LvmengBattle/Mod/Cage/Seccomp 移植 + 私有 JNI 桥）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LMSKZS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$LMSKZS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[ -d "$NDK" ] || NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
DIAG="${LMSKZS_DIAG:-0}"
if [ "$DIAG" = "1" ]; then
  STAGE="$NIXIANG/13_scratch/lmskzs_ndk_diag"
  OUTDIR="$LMSKZS/build/native-diag"
  EXTRA="STARRY_DIAG=1"
else
  STAGE="$NIXIANG/13_scratch/lmskzs_ndk"
  OUTDIR="$LMSKZS/build/native"
  EXTRA=""
fi
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp -R "$LMSKZS/native/." "$STAGE/src/"
w() { cygpath -m "$1"; }
if [ -n "$EXTRA" ]; then
  "$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" "$EXTRA" -j8
else
  "$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
fi
[ -f "$STAGE/libs/arm64-v8a/liblmskzs_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$OUTDIR/arm64-v8a"
cp -f "$STAGE/libs/arm64-v8a/liblmskzs_hook.so" "$OUTDIR/arm64-v8a/liblmskzs_hook.so"
SO="$OUTDIR/arm64-v8a/liblmskzs_hook.so"
LC_ALL=C grep -aqF "[LMSKZS]" "$SO" || { echo "ERROR: hook so missing [LMSKZS]" >&2; exit 1; }
LC_ALL=C grep -aqF "LmskzsHooks_nativeSync" "$SO" || { echo "ERROR: hook so missing LmskzsHooks_nativeSync" >&2; exit 1; }
LC_ALL=C grep -aqF "JNI_OnLoad" "$SO" || { echo "ERROR: hook so missing JNI_OnLoad" >&2; exit 1; }
echo "[hook] variant=$([ "$DIAG" = "1" ] && echo diag || echo release) -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"
