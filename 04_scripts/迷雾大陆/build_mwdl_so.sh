#!/usr/bin/env bash
# Mwdl native build with an ASCII-only scratch output directory.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"

JNI_DIR="$NIXIANG_ROOT/mod菜单/starry-mod-menu/app/src/main/jni"
WORK_ROOT="$NIXIANG_ROOT/13_scratch/mwdl_ndk"
OBJ_DIR="$WORK_ROOT/obj"
LIBS_DIR="$WORK_ROOT/libs"
DEST_DIR="$NIXIANG_ROOT/mod菜单/starry-mod-menu/app/src/libs_mwdl/arm64-v8a"
DEST="$DEST_DIR/libstarry_magic.so"

resolve_ndk() {
  if [[ -n "${NIXIANG_NDK_HOME:-}" && -d "$NIXIANG_NDK_HOME" ]]; then
    printf '%s\n' "$NIXIANG_NDK_HOME"
    return 0
  fi
  local roots=()
  [[ -n "${ANDROID_SDK_ROOT:-}" ]] && roots+=("$ANDROID_SDK_ROOT")
  [[ -n "${ANDROID_HOME:-}" ]] && roots+=("$ANDROID_HOME")
  [[ -n "${LOCALAPPDATA:-}" ]] && roots+=("$LOCALAPPDATA/Android/Sdk")
  roots+=("$HOME/Android/Sdk")
  local root
  for root in "${roots[@]+"${roots[@]}"}"; do
    if [[ -d "$root/ndk/27.0.12077973" ]]; then
      printf '%s\n' "$root/ndk/27.0.12077973"
      return 0
    fi
  done
  return 1
}

NDK="$(resolve_ndk)" || {
  echo "ERROR: 未找到 NDK 27.0.12077973；可用 NIXIANG_NDK_HOME 指定" >&2
  exit 1
}
NDK_BUILD="$NDK/ndk-build.cmd"
[[ -f "$NDK_BUILD" ]] || NDK_BUILD="$NDK/ndk-build"
[[ -f "$NDK_BUILD" ]] || {
  echo "ERROR: ndk-build 不存在: $NDK" >&2
  exit 1
}

mkdir -p "$OBJ_DIR" "$LIBS_DIR" "$DEST_DIR"
OBJ_DIR_WIN="$(cygpath -m "$OBJ_DIR" 2>/dev/null || printf '%s' "$OBJ_DIR")"
LIBS_DIR_WIN="$(cygpath -m "$LIBS_DIR" 2>/dev/null || printf '%s' "$LIBS_DIR")"
cd "$JNI_DIR"
MSYS_NO_PATHCONV=1 "$NDK_BUILD" \
  NDK_PROJECT_PATH=../.. \
  APP_BUILD_SCRIPT=./Android_mwdl.mk \
  NDK_APPLICATION_MK=./Application.mk \
  "NDK_OUT=$OBJ_DIR_WIN" \
  "NDK_LIBS_OUT=$LIBS_DIR_WIN" \
  -j"${MWDL_BUILD_JOBS:-4}"

BUILT="$LIBS_DIR/arm64-v8a/libstarry_magic.so"
[[ -f "$BUILT" ]] || {
  echo "ERROR: 构建产物不存在: $BUILT" >&2
  exit 1
}
cp -f "$BUILT" "$DEST"

printf 'built=%s\n' "$DEST"
printf 'size=%s\n' "$(wc -c < "$DEST" | tr -d '[:space:]')"
printf 'md5=%s\n' "$(md5 -q "$DEST" 2>/dev/null || md5sum "$DEST" | awk '{print $1}')"
printf 'sha256=%s\n' "$(shasum -a 256 "$DEST" | awk '{print $1}')"
grep -a -q 'starry_mwdl_kh' "$DEST"
grep -a -q 'starry_mwdl_nocheat_stage' "$DEST"
echo "PASS: mwdl so strings"
