#!/usr/bin/env bash
# 现代战舰 — xdzj 正式 native hook（arm64-v8a，仅含「快速装填」功能，不含诊断探针）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
XDZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$XDZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/xdzj_ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/src/Dobby/arm64-v8a" "$STAGE/obj" "$STAGE/libs"
cp "$XDZJ/native/XdzjMod.cpp" "$XDZJ/native/XdzjMod.h" "$XDZJ/native/FastReload.cpp" "$XDZJ/native/Android.mk" "$XDZJ/native/Application.mk" "$STAGE/src/"
cp "$XDZJ/native/Dobby/dobby.h" "$STAGE/src/Dobby/"
cp "$XDZJ/native/Dobby/arm64-v8a/libdobby.a" "$STAGE/src/Dobby/arm64-v8a/"
w() { cygpath -m "$1" 2>/dev/null || printf '%s' "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" \
  -j8
SO_OUT="$STAGE/libs/arm64-v8a/libxdzj_hook.so"
[ -f "$SO_OUT" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$XDZJ/build/native/arm64-v8a"
cp -f "$SO_OUT" "$XDZJ/build/native/arm64-v8a/libxdzj_hook.so"
SO="$XDZJ/build/native/arm64-v8a/libxdzj_hook.so"
LC_ALL=C grep -aqF '[Xdzj]' "$SO" || { echo "ERROR: hook so missing [Xdzj] tag" >&2; exit 1; }
LC_ALL=C grep -aqF 'fastreload' "$SO" || { echo "ERROR: missing fastreload impl" >&2; exit 1; }
if LC_ALL=C grep -aqF 'xd_probe_on_hit' "$SO" || LC_ALL=C grep -aqF 'probe install done' "$SO"; then
  echo "ERROR: probe strings found in release so" >&2
  exit 1
fi
echo "[hook] done -> $SO ($(wc -c < "$SO") B, size $(wc -c < "$SO") B)"
