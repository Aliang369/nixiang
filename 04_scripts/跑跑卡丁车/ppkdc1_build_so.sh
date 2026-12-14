#!/usr/bin/env bash
# ================================================================
#  跑跑卡丁车 1.48.2 定制版（ppkdc1）— build_so 阶段后端
#  modern 注册表版：直编 Android_ppkdc1.mk（不切共享 Android.mk）
#  产物：mod菜单/starry-mod-menu/libs_ppkdc1/arm64-v8a/libstarry_magic.so
#
#  要点：
#   · 私有 Application_ppkdc1.mk：APP_STL := c++_static（签名块载荷下进程
#     没有 libc++_shared.so 提供者，硬约束 B4/D9）
#   · 仓库路径含中文（mod菜单）→ Windows 侧在 13_scratch/ppkdc1_ndk 纯 ASCII
#     暂存目录构建（stages.md Windows 中文路径规则），再拷回 libs_ppkdc1
#   · NDK_OUT/NDK_LIBS_OUT 传绝对路径（相对路径会被解析到 app/ 下 → 旧 so 顶包）
#   · 菜单串字节校验 + NEEDED 断言
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
JNI="$STARRY_SRC/app/src/main/jni"
OUT_LIBS="$STARRY_SRC/libs_ppkdc1"
OBJ="$STARRY_SRC/obj_ppkdc1"
SO="$OUT_LIBS/arm64-v8a/libstarry_magic.so"
MK="$JNI/Android_ppkdc1.mk"
APP_MK="$JNI/Application_ppkdc1.mk"
TAG="Ppkdc1"
GID="ppkdc1"
ABI="${1:-arm64-v8a}"

hash256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum | awk '{print $1}'; else shasum -a 256 | awk '{print $1}'; fi; }
md5f()    { if command -v md5sum   >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}'; else md5 -q "$1"; fi; }
ncpu()    { if command -v nproc >/dev/null 2>&1; then nproc; else sysctl -n hw.ncpu 2>/dev/null || echo 8; fi; }
winpath() { if command -v cygpath >/dev/null 2>&1; then cygpath -m -- "$1"; else echo "$1"; fi; }

ndk_ok() {
  [ -x "$1/ndk-build" ] && return 0
  [ -x "$1/prebuilt/windows-x86_64/bin/make.exe" ] && [ -f "$1/build/core/build-local.mk" ] && return 0
  return 1
}

resolve_ndk() {
  local cand
  for cand in "${ANDROID_NDK_HOME:-}" \
              "$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c" \
              "$(cygpath -u "${LOCALAPPDATA:-/c/Users/Administrator/AppData/Local}" 2>/dev/null)/Android/Sdk/ndk/27.0.12077973"; do
    [ -n "$cand" ] && [ -d "$cand" ] && ndk_ok "$cand" && { echo "$cand"; return 0; }
  done
  return 1
}

NDK="$(resolve_ndk)" || { echo "ERROR: 找不到可用 NDK（设 ANDROID_NDK_HOME 或检查 01_tools/android-sdk/ndk）" >&2; exit 1; }

ndk_build() {
  if [ -x "$NDK/ndk-build" ]; then
    "$NDK/ndk-build" "$@"
  else
    "$NDK/prebuilt/windows-x86_64/bin/make.exe" -O \
      -f "$NDK/build/core/build-local.mk" SHELL=cmd "$@"
  fi
}

[ -f "$MK" ]     || { echo "ERROR: 缺 $MK" >&2; exit 1; }
[ -f "$APP_MK" ] || { echo "ERROR: 缺 $APP_MK" >&2; exit 1; }
[ -f "$JNI/Games/Ppkdc1Mod.cpp" ] || { echo "ERROR: 缺 Ppkdc1Mod.cpp" >&2; exit 1; }
[ -f "$JNI/Games/Ppkdc1Entry.cpp" ] || { echo "ERROR: 缺 Ppkdc1Entry.cpp" >&2; exit 1; }

# ---- ASCII 暂存（工作区内）----
STAGE_ROOT="$NIXIANG/13_scratch/ppkdc1_ndk"
BUILD_JNI="$STAGE_ROOT/jni"
BUILD_OUT="$STAGE_ROOT/obj"
BUILD_LIBS="$STAGE_ROOT/libs"
echo "[build_so] NDK  = $NDK"
echo "[build_so] STAGE= $STAGE_ROOT"
rm -rf "$STAGE_ROOT"
mkdir -p "$BUILD_JNI" "$BUILD_OUT" "$BUILD_LIBS"
cp -a "$JNI"/. "$BUILD_JNI"/

BUILD_MK="$BUILD_JNI/Android_ppkdc1.mk"
BUILD_APP_MK="$BUILD_JNI/Application_ppkdc1.mk"

BUILD_RC=0
( cd "$BUILD_JNI" && ndk_build \
  NDK_PROJECT_PATH="$(winpath "$STAGE_ROOT")" \
  APP_BUILD_SCRIPT="$(winpath "$BUILD_MK")" \
  NDK_APPLICATION_MK="$(winpath "$BUILD_APP_MK")" \
  NDK_OUT="$(winpath "$BUILD_OUT")" \
  NDK_LIBS_OUT="$(winpath "$BUILD_LIBS")" \
  APP_ABI="$ABI" \
  -j"$(ncpu)" ) || BUILD_RC=$?
[ "$BUILD_RC" -eq 0 ] || { echo "ERROR: ndk-build rc=$BUILD_RC" >&2; exit 1; }

BUILT="$BUILD_LIBS/$ABI/libstarry_magic.so"
[ -f "$BUILT" ] || { echo "ERROR: 构建未产出 $BUILT" >&2; exit 1; }
mkdir -p "$OUT_LIBS/$ABI"
cp -f "$BUILT" "$SO"
[ -f "$SO" ] || { echo "ERROR: 未复制到 $SO" >&2; exit 1; }

# ---- 菜单串/身份字节校验（LC_ALL=C grep -a，不依赖 locale）----
check_has() {
  local s="$1"
  LC_ALL=C grep -a -F -q -- "$s" "$SO" || { echo "ERROR: $SO 缺少字节串: $s" >&2; exit 1; }
}
check_has "[$TAG]"
check_has "$GID"
check_has "Toggle_无限防御"
check_has "Toggle_集气速度"
check_has "Toggle_加速"
check_has "Slider_速度倍率"
if LC_ALL=C grep -a -F -q -- "Toggle_提前跑" "$SO"; then
  echo "ERROR: $SO 仍含 Toggle_提前跑（原版功能混入）" >&2; exit 1
fi
if LC_ALL=C grep -a -F -q -- "[Ppkdc]" "$SO"; then
  echo "ERROR: $SO 仍含原版 [Ppkdc] 标签" >&2; exit 1
fi
check_has "TryReplaceEffect"

# ---- NEEDED 断言：静态 STL，不得依赖 libc++_shared.so ----
READELF="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-readelf.exe"
if [ -x "$READELF" ]; then
  NEEDED="$("$READELF" -d "$SO" | sed -n 's/.*Shared library: \[\(.*\)\].*/\1/p')"
  echo "[check] NEEDED: $(echo "$NEEDED" | tr '\n' ' ')"
  if echo "$NEEDED" | grep -qx 'libc++_shared.so'; then
    echo "ERROR: so 仍依赖 libc++_shared.so —— APP_STL 未生效" >&2; exit 1
  fi
fi

echo "[build_so] done -> $SO"
echo "[build_so] size   = $(wc -c <"$SO" | tr -d ' ') B"
echo "[build_so] md5    = $(md5f "$SO")"
echo "[build_so] sha256 = $(hash256 <"$SO")"
