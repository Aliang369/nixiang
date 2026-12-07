#!/usr/bin/env bash
# 契约与冒险：英雄传说（qyymyxcs）星光 native 壳构建
# 蓝本：04_scripts/_common/GAME_CONFIG_PATTERN.md 的 modern 注册表路线；
# 本文件只做平台适配（Win Git Bash / mac），不减少任何断言。
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../_common/env.sh
. "$HERE/../_common/env.sh"

NDK="${NIXIANG_NDK:-$NIXIANG_ROOT/01_tools/android-sdk/ndk/android-ndk-r27c}"
JNI="$NIXIANG_ROOT/mod菜单/starry-mod-menu/app/src/main/jni"
OUT="${QY426_NDK_OUT:-$NIXIANG_ROOT/13_scratch/qy426_ndk}"

case "$OUT" in
  "$NIXIANG_ROOT"/13_scratch/qy426_ndk) ;;
  *) echo "ERROR: 输出目录必须是工作区内 13_scratch/qy426_ndk（实际 ${OUT}）" >&2; exit 1;;
esac

[ -d "$JNI" ] || { echo "ERROR: JNI 目录不存在: $JNI" >&2; exit 1; }
NDK_BUILD="$NDK/build/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build 不存在: $NDK_BUILD" >&2; exit 1; }
if [ -f "$NDK/prebuilt/windows-x86_64/bin/make.exe" ]; then
  export GNUMAKE="${GNUMAKE:-$NDK/prebuilt/windows-x86_64/bin/make.exe}"
fi

rm -rf "$OUT"
mkdir -p "$OUT/obj" "$OUT/libs"

cd "$JNI"
"$NDK_BUILD" \
  NDK_PROJECT_PATH="$(cd "$JNI/../.." && pwd)" \
  APP_BUILD_SCRIPT="$JNI/Android_qyymyxcs.mk" \
  NDK_APPLICATION_MK="$JNI/Application.mk" \
  NDK_OUT="$OUT/obj" \
  NDK_LIBS_OUT="$OUT/libs" \
  SHELL=cmd \
  -j8

SO="$OUT/libs/arm64-v8a/libstarry_magic.so"
[ -f "$SO" ] || { echo "ERROR: 未产出 $SO" >&2; exit 1; }
echo "PASS  $SO $(stat -c %s "$SO") B md5=$(md5sum "$SO" | cut -d' ' -f1)"
