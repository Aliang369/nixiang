#!/usr/bin/env bash
# 冰原守卫者 1.5.2 — 构建 arm64 星光 so（Byswz 注册表）
#
# 用法:
#   bash 04_scripts/冰原守卫者/byswz_build_so.sh
#
# 输出:
#   13_scratch/byswz_ndk/libs/arm64-v8a/libstarry_magic.so
#   并同步到 mod菜单/starry-mod-menu/app/src/main/jniLibs/arm64-v8a/
#
# Windows 约束（AGENTS §3.2）:
#   - .sh 只跑 Git Bash；
#   - 输出目录纯 ASCII 且在工作区内（13_scratch/byswz_ndk）；
#   - NDK_OUT / NDK_LIBS_OUT 用绝对路径，避免 -C 解析到 app/ 下；
#   - 不手写 local.properties（gradle 另由 surgical 脚本处理）。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=../_common/env.sh
source "$SCRIPT_DIR/../_common/env.sh"

STARRY="$NIXIANG_ROOT/mod菜单/starry-mod-menu"
JNI="$STARRY/app/src/main/jni"
NDK="${NIXIANG_NDK:-$NIXIANG_ROOT/01_tools/android-sdk/ndk/android-ndk-r27c}"
OUT="$NIXIANG_ROOT/13_scratch/byswz_ndk/obj"
LIBS="$NIXIANG_ROOT/13_scratch/byswz_ndk/libs"

[[ -f "$JNI/Android_byswz.mk" ]] || { echo "ERROR: missing Android_byswz.mk" >&2; exit 1; }
[[ -d "$NDK" ]] || { echo "ERROR: NDK not found: $NDK" >&2; exit 1; }

mkdir -p "$OUT" "$LIBS"

echo "[byswz] ndk-build"
if [ "${NIXIANG_HOST:-}" = "win" ]; then
  ( cd "$JNI" && cmd //c "$(cygpath -w "$NDK/ndk-build.cmd") \
      NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_byswz.mk \
      NDK_APPLICATION_MK=./Application.mk APP_ABI=arm64-v8a \
      NDK_OUT=$(cygpath -m "$OUT") NDK_LIBS_OUT=$(cygpath -m "$LIBS") -j4" )
else
  ( cd "$JNI" && "$NDK/ndk-build" \
      NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_byswz.mk \
      NDK_APPLICATION_MK=./Application.mk APP_ABI=arm64-v8a \
      NDK_OUT="$OUT" NDK_LIBS_OUT="$LIBS" -j4 )
fi

SO="$LIBS/arm64-v8a/libstarry_magic.so"
[[ -f "$SO" ]] || { echo "ERROR: missing $SO" >&2; exit 1; }

# 本游戏标签 / 补丁串 / 鉴权串自检（按字节搜，中文不参与）
for pat in 'Byswz' 'byswz' 'patch v3' '25910973'; do
  n="$(LC_ALL=C grep -ac "$pat" "$SO" || true)"
  [[ "${n:-0}" -ge 1 ]] || { echo "ERROR: so 缺 $pat" >&2; exit 1; }
done
for pat in 'Byyxx2' 'Dwct' 'Gjc2' 'Nhsy2' 'Zzz'; do
  n="$(LC_ALL=C grep -ac "$pat" "$SO" || true)"
  [[ "${n:-0}" -eq 0 ]] || { echo "ERROR: so 残留上一款标签 $pat" >&2; exit 1; }
done

mkdir -p "$STARRY/app/src/main/jniLibs/arm64-v8a"
cp -f "$SO" "$STARRY/app/src/main/jniLibs/arm64-v8a/libstarry_magic.so"

echo "[byswz] so=$SO"
echo "[byswz] md5=$(md5sum "$SO" | awk '{print $1}')"
echo "[byswz] jniLibs 已同步"
