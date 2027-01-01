#!/usr/bin/env bash
# 爆裂防线 blfx 私有 native hook（libblfx_hook.so，arm64-v8a，c++_static，零 Dobby）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BLFX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BLFX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-}"
if [ -z "$NDK" ] || [ ! -d "$NDK" ]; then
  for c in "$(cygpath -m "${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk")/ndk/27.0.12077973" \
           "$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"; do
    if [ -d "$c" ]; then NDK="$c"; break; fi
  done
fi
[ -d "$NDK" ] || { echo "ERROR: NDK 27.0.12077973 not found" >&2; exit 1; }
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/blfx/ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp "$BLFX/native/BlfxMod.cpp" "$BLFX/native/Android.mk" "$BLFX/native/Application.mk" "$STAGE/src/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
SO="$STAGE/libs/arm64-v8a/libblfx_hook.so"
[ -f "$SO" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$BLFX/build/native/arm64-v8a"
cp -f "$SO" "$BLFX/build/native/arm64-v8a/libblfx_hook.so"
DST="$BLFX/build/native/arm64-v8a/libblfx_hook.so"
for t in "[blfx]" "BlfxHooks_nativeSync" "JNI_OnLoad" "zbCombatSystem" "curHp" "maxHp"; do
  LC_ALL=C grep -aqF "$t" "$DST" || { echo "ERROR: hook so missing $t" >&2; exit 1; }
done
if LC_ALL=C grep -aqF "blfx_probe.txt" "$DST"; then echo "ERROR: release hook contains legacy probe file marker" >&2; exit 1; fi
echo "[hook] done -> $DST ($(wc -c < "$DST" | tr -d ' ') B, md5 $(md5sum "$DST" | awk '{print $1}'))"
