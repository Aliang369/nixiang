#!/usr/bin/env bash
# ================================================================
#  二重螺旋（com.hero.dna.gf 1.8.223.1 / vc20，TapTap 渠道）— build_so 阶段后端
#  modern 注册表版：直编 Android_ezlx.mk（不切共享 Android.mk）
#  产物：mod菜单/starry-mod-menu/libs_ezlx/arm64-v8a/libstarry_magic.so
#
#  底包只有 arm64-v8a（22 个 .so，无 lib/x86_64），设备 primaryCpuAbi=arm64-v8a
#  ⇒ 只出 arm64；雷电以 ARM 原生桥执行，Dobby 按 ARM64 地址工作（同斌哥壳）。
#
#  防呆四件套（照 04_scripts/魂坠深境/hzsj_build_so.sh）：
#   1 绝对路径 NDK_OUT / NDK_LIBS_OUT
#   2 obj stamp：mk / Application.mk / 开关变化 → 清 obj 全量重编
#   3 链接活动保险：有新 .o 但 so 字节未变 = 旧 so 顶包 → FAIL
#   4 菜单串按字节校验（LC_ALL=C grep -a；strings 不认 UTF-8 中文）
#
#  Windows 专有两条：
#   A. 本机 NDK 27 只有 ndk-build.cmd → 直调 prebuilt/windows-x86_64/bin/make.exe
#   B. 仓库路径含中文（mod菜单）→ 在 ASCII 暂存目录构建，再把 so 拷回 libs_ezlx
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
JNI="$STARRY_SRC/app/src/main/jni"
OUT_LIBS="$STARRY_SRC/libs_ezlx"
OBJ="$STARRY_SRC/obj_ezlx"
SO="$OUT_LIBS/arm64-v8a/libstarry_magic.so"
MK="$JNI/Android_ezlx.mk"
APP_MK="$JNI/Application.mk"
TAG="ezlx"

hash256() { sha256sum | awk '{print $1}'; }
md5f()    { md5sum "$1" | awk '{print $1}'; }
ncpu()    { nproc 2>/dev/null || echo 8; }
winpath() { cygpath -m -- "$1"; }

if [ -n "${ANDROID_NDK_HOME:-}" ] && [ -x "$ANDROID_NDK_HOME/prebuilt/windows-x86_64/bin/make.exe" ]; then
  NDK="$ANDROID_NDK_HOME"
else
  NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
fi
[ -x "$NDK/prebuilt/windows-x86_64/bin/make.exe" ] || {
  echo "ERROR: 找不到可用 NDK（${NDK}）" >&2; exit 1;
}

ndk_build() {
  "$NDK/prebuilt/windows-x86_64/bin/make.exe" -O \
    -f "$NDK/build/core/build-local.mk" SHELL=cmd "$@"
}

[ -f "$MK" ]     || { echo "ERROR: 缺 $MK" >&2; exit 1; }
[ -f "$APP_MK" ] || { echo "ERROR: 缺 $APP_MK" >&2; exit 1; }

BUILD_JNI="$JNI"; BUILD_OUT="$OBJ"; BUILD_LIBS="$OUT_LIBS"; STAGED=0
if [ "$(printf '%s' "$JNI" | LC_ALL=C tr -d '\000-\177' | wc -c | tr -d ' ')" != "0" ]; then
  STAGE_ROOT="$(cygpath -u "${LOCALAPPDATA:-/tmp}")/Temp/${TAG}_build"
  BUILD_JNI="$STAGE_ROOT/jni"; BUILD_OUT="$STAGE_ROOT/obj"; BUILD_LIBS="$STAGE_ROOT/libs"
  STAGED=1
fi

echo "[build_so] NDK   = $NDK"
echo "[build_so] SRC   = $STARRY_SRC"
echo "[build_so] OUT   = $SO"
if [ "$STAGED" = "1" ]; then
  echo "[build_so] 路径非 ASCII → ASCII 暂存构建：$STAGE_ROOT"
  rm -rf "$BUILD_JNI"
  mkdir -p "$BUILD_JNI"
  cp -a "$JNI"/. "$BUILD_JNI"/
  BUILD_MK="$BUILD_JNI/Android_ezlx.mk"; BUILD_APP_MK="$BUILD_JNI/Application.mk"
else
  BUILD_MK="$MK"; BUILD_APP_MK="$APP_MK"
fi

CFG_HASH="$( (cat "$MK" "$APP_MK"; printf 'TRACE=%s\nDIAG=%s\n' \
  "${STARRY_TRACE:-}" "${STARRY_DIAG:-}") | hash256 )"
STAMP="$OBJ/.build_stamp"
if [ -f "$STAMP" ] && [ "$(cat "$STAMP" 2>/dev/null)" != "$CFG_HASH" ]; then
  echo "[stamp] 构建配置变化 → 清 obj 强制全量重编"
  rm -rf "$OBJ" "$BUILD_OUT"
fi

SO_MD5_BEFORE="none"
[ -f "$SO" ] && SO_MD5_BEFORE="$(md5f "$SO")"
T0="$(mktemp)"; touch "$T0"

BUILD_RC=0
( cd "$BUILD_JNI" && ndk_build \
  NDK_PROJECT_PATH="$(winpath "$BUILD_JNI/../..")" \
  APP_BUILD_SCRIPT="$(winpath "$BUILD_MK")" \
  NDK_APPLICATION_MK="$(winpath "$BUILD_APP_MK")" \
  APP_ABI="arm64-v8a" \
  NDK_OUT="$(winpath "$BUILD_OUT")" \
  NDK_LIBS_OUT="$(winpath "$BUILD_LIBS")" \
  -j"$(ncpu)" ) || BUILD_RC=$?

NEW_O="$(find "$BUILD_OUT" -name '*.o' -newer "$T0" 2>/dev/null | head -1 || true)"
rm -f "$T0"
[ "$BUILD_RC" -eq 0 ] || { echo "ERROR: ndk-build rc=$BUILD_RC" >&2; exit 1; }

if [ "$STAGED" = "1" ]; then
  mkdir -p "$OUT_LIBS/arm64-v8a"
  cp -f "$BUILD_LIBS/arm64-v8a/"*.so "$OUT_LIBS/arm64-v8a/"
fi

[ -f "$SO" ] || { echo "ERROR: 构建未产出 $SO" >&2; exit 1; }

if [ -n "$NEW_O" ] && [ "$(md5f "$SO")" = "$SO_MD5_BEFORE" ]; then
  echo "ERROR: 有新 .o 但 $SO 字节未变 —— 旧 so 顶包嫌疑" >&2
  exit 1
fi

mkdir -p "$OBJ" && echo "$CFG_HASH" > "$STAMP"

check_menu() {
  local s="$1" n
  n="$(LC_ALL=C grep -ac "$s" "$SO" 2>/dev/null || true)"
  [ -n "$n" ] || n=0
  [ "$n" -ge 1 ] || { echo "ERROR: $SO 不含菜单串「${s}」" >&2; exit 1; }
  echo "[check] 菜单串 OK: $s (x$n)"
}
check_menu "Slider_伤害倍率:1:100:1"
check_menu "Slider_移速倍率:1:5:1"
check_menu "Toggle_无敌"
LC_ALL=C grep -aq '\[Ezlx\]' "$SO" || { echo "ERROR: $SO 缺 [Ezlx] 标签" >&2; exit 1; }
LC_ALL=C grep -aq 'libUE4.so' "$SO" || { echo "ERROR: $SO 缺 libUE4.so 等待库名" >&2; exit 1; }
LC_ALL=C grep -aq 'ezlx' "$SO" || { echo "ERROR: $SO 缺 game_id ezlx" >&2; exit 1; }

echo "[build_so] done → $SO"
echo "[build_so] size = $(wc -c <"$SO" | tr -d ' ') B"
echo "[build_so] md5  = $(md5f "$SO")"
echo "[build_so] sha256 = $(sha256sum "$SO" | awk '{print $1}')"
