#!/usr/bin/env bash
# 追迹迷城：构建 libstarry_magic.so，强制刷新 jniLibs 并校验游戏标签。
# 2026-11-11 起走**游戏私有 mk** Android_zjmc.mk 隔离构建：公共 Android.mk 的 ZJMC
# 激活段是注释态且属受保护文件（游戏执行会话禁改），切公共 mk 还会波及其他游戏出包。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
STARRY_SRC="$NIXIANG_ROOT/mod菜单/starry-mod-menu"
JNI_DIR="$STARRY_SRC/app/src/main/jni"
MK="$JNI_DIR/Android_zjmc.mk"
NDK="${ANDROID_NDK_HOME:-}"
if [[ -z "$NDK" ]]; then
  for _cand in \
    "${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk/ndk/27.0.12077973" \
    "$HOME/Library/Android/sdk/ndk/27.0.12077973" \
    "$NIXIANG_ROOT/01_tools/android-sdk/ndk/27.0.12077973"; do
    [[ -d "$_cand" ]] && { NDK="$_cand"; break; }
  done
  if [[ -z "$NDK" ]]; then
    NDK="$(ls -d "${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk/ndk/"* 2>/dev/null | sort -V | tail -1 || true)"
  fi
  unset _cand
fi
[[ -n "$NDK" ]] || { echo "错误: 找不到 Android NDK（设 ANDROID_NDK_HOME）" >&2; exit 1; }
NDK_BUILD="$NDK/ndk-build"
[[ -x "$NDK_BUILD" ]] || NDK_BUILD="$NDK/ndk-build.cmd"
[[ -f "$NDK_BUILD" ]] || { echo "错误: ndk-build 不存在: $NDK_BUILD" >&2; exit 1; }
OBJ_DIR="$STARRY_SRC/obj_zjmc"
LIBS_DIR="$STARRY_SRC/libs_zjmc"

# Windows 构建四禁：NDK 输出必须纯 ASCII。源路径含中文（mod菜单）时，
# 在 13_scratch/zjmc_ndk 做 ASCII 暂存构建，产物再回填 libs_zjmc。
BUILD_JNI="$JNI_DIR"
if [[ "${NIXIANG_HOST:-}" == "win" ]]; then
  STAGE="$NIXIANG_ROOT/13_scratch/zjmc_ndk"
  rm -rf "$STAGE"
  mkdir -p "$STAGE/jni"
  cp -R "$JNI_DIR/." "$STAGE/jni/"
  BUILD_JNI="$STAGE/jni"
  OBJ_DIR="$STAGE/obj"
  LIBS_DIR="$STAGE/libs"
fi

[[ -f "$MK" ]] || { echo "错误: 缺少私有构建脚本: $MK" >&2; exit 1; }
grep -Eq '^[[:space:]]*LOCAL_CFLAGS[[:space:]]*\+=[[:space:]]*-DENABLE_UNITY_HOOK[[:space:]]+-DSTARRY_GAME_ZJMC' "$MK" \
  || { echo "错误: Android_zjmc.mk 未激活 STARRY_GAME_ZJMC" >&2; exit 1; }
grep -Eq '^[[:space:]]*LOCAL_SRC_FILES[[:space:]]*:=[[:space:]]*Main.cpp Games/ZjmcMod.cpp' "$MK" \
  || { echo "错误: Android_zjmc.mk 未编入 Games/ZjmcMod.cpp" >&2; exit 1; }

rm -rf "$OBJ_DIR" "$LIBS_DIR"
(cd "$BUILD_JNI" && \
  "$NDK_BUILD" \
    NDK_PROJECT_PATH="$(cd "$BUILD_JNI/../.." && pwd)" \
    APP_BUILD_SCRIPT="$BUILD_JNI/Android_zjmc.mk" \
    NDK_APPLICATION_MK="$BUILD_JNI/Application.mk" \
    NDK_OUT="$OBJ_DIR" \
    NDK_LIBS_OUT="$LIBS_DIR" \
    -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)")

SO="$LIBS_DIR/arm64-v8a/libstarry_magic.so"
[[ -f "$SO" ]] || { echo "错误: so 未产出: $SO" >&2; exit 1; }
LC_ALL=C grep -a -q '\[Zjmc\]' "$SO" || { echo "错误: so 缺少 [Zjmc]" >&2; exit 1; }
LC_ALL=C grep -a -q 'zjmc' "$SO" || { echo "错误: so 缺少 zjmc" >&2; exit 1; }
if LC_ALL=C grep -a -q '\[Cstjjs\]' "$SO"; then
  echo "错误: so 残留 [Cstjjs]" >&2
  exit 1
fi

for dest in \
  "$STARRY_SRC/libs_zjmc/arm64-v8a" \
  "$STARRY_SRC/app/src/main/jniLibs/arm64-v8a" \
  "$STARRY_SRC/app/src/main/libs/arm64-v8a" \
  "$STARRY_SRC/app/libs/arm64-v8a"
do
  mkdir -p "$dest"
  cp -f "$SO" "$dest/libstarry_magic.so"
done

case "$(uname -s 2>/dev/null || echo unknown)" in
  MINGW*|MSYS*|CYGWIN*) NM_PREBUILT="windows-x86_64" ;;
  *)                    NM_PREBUILT="darwin-x86_64" ;;
esac
NM="${NDK}/toolchains/llvm/prebuilt/${NM_PREBUILT}/bin/llvm-nm"
[[ -x "$NM" ]] || NM="$NM.exe"
if [[ -x "$NM" ]]; then
  "$NM" -D --defined-only "$SO" | grep -q 'JNI_OnLoad' \
    || { echo "错误: so 未导出 JNI_OnLoad" >&2; exit 1; }
fi

cat <<EOF
so=$SO
md5=$(md5 -q "$SO")
sha256=$(shasum -a 256 "$SO" | awk '{print $1}')
size=$(stat -f '%z' "$SO")
jniLibs=$STARRY_SRC/app/src/main/jniLibs/arm64-v8a/libstarry_magic.so
EOF
