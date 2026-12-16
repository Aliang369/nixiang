#!/usr/bin/env bash
# ================================================================
#  黑子的篮球：街头对决 (com.dyyfgame.kuroko.cn 1601.1608.0 / vc1608) — build_so 阶段后端
#  modern 注册表版：直编 Android_hzdlq.mk（不切共享 Android.mk）
#  产物：mod菜单/starry-mod-menu/libs_hzdlq/<abi>/libstarry_magic.so
#
#  防呆四件套（照范本 hzsj_build_so.sh）：
#   1 绝对路径 NDK_OUT / NDK_LIBS_OUT（相对路径会被 -C 解析到 app/ 下 → 假成功）
#   2 obj stamp：mk / Application.mk / 开关变化 → 清 obj 全量重编
#   3 链接活动保险：本次有新 .o 但 so 字节未变 = 旧 so 顶包 → FAIL
#   4 菜单串按字节校验（LC_ALL=C grep -a；strings 不认 UTF-8 中文）
#
#  Windows 两条（同 hzsj/zzz/mxyzt）：
#   A. 本机 NDK 只有 make.exe（无 bash 版 ndk-build）→ 直调 prebuilt/windows-x86_64/bin/make.exe
#   B. 仓库路径含中文（mod菜单）→ 在 ASCII 暂存目录构建，再把 so 拷回 libs_hzdlq
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
JNI="$STARRY_SRC/app/src/main/jni"
OUT_LIBS="$STARRY_SRC/libs_hzdlq"
OBJ="$STARRY_SRC/obj_hzdlq"
ABI="${1:-arm64-v8a}"
SO="$OUT_LIBS/$ABI/libstarry_magic.so"
MK="$JNI/Android_hzdlq.mk"
APP_MK="$JNI/Application.mk"
TAG="hzdlq"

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
  local base v d
  # win: %LOCALAPPDATA%\Android\Sdk\ndk；mac: ~/Library/Android/sdk/ndk（先问 env.sh）
  if [ -n "${ANDROID_SDK_ROOT:-}" ] && [ -d "$ANDROID_SDK_ROOT/ndk" ]; then
    base="$ANDROID_SDK_ROOT/ndk"
  elif [ -n "${LOCALAPPDATA:-}" ]; then
    base="$(cygpath -u "$LOCALAPPDATA" 2>/dev/null || echo "$LOCALAPPDATA")/Android/Sdk/ndk"
  else
    base="${HOME}/Library/Android/sdk/ndk"
  fi
  for v in 27.0.12077973 29.0.14033849 26.3.11579264; do
    if ndk_ok "$base/$v"; then echo "$base/$v"; return 0; fi
  done
  for d in "$base"/*; do
    if ndk_ok "$d"; then echo "$d"; return 0; fi
  done
  return 1
}

if [ -n "${ANDROID_NDK_HOME:-}" ] && ndk_ok "$ANDROID_NDK_HOME"; then
  NDK="$ANDROID_NDK_HOME"
else
  NDK="$(resolve_ndk)" || { echo "ERROR: 找不到可用 NDK" >&2; exit 1; }
fi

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

BUILD_JNI="$JNI"; BUILD_OUT="$OBJ"; BUILD_LIBS="$OUT_LIBS"; STAGED=0
if [ "$(printf '%s' "$JNI" | LC_ALL=C tr -d '\000-\177' | wc -c | tr -d ' ')" != "0" ]; then
  if command -v cygpath >/dev/null 2>&1; then
    STAGE_ROOT="$(cygpath -u "${LOCALAPPDATA:-/tmp}")/Temp/${TAG}_build"
  else
    STAGE_ROOT="/tmp/${TAG}_build"
  fi
  BUILD_JNI="$STAGE_ROOT/jni"; BUILD_OUT="$STAGE_ROOT/obj"; BUILD_LIBS="$STAGE_ROOT/libs"
  STAGED=1
fi

echo "[build_so] NDK   = $NDK"
echo "[build_so] ABI   = $ABI"
echo "[build_so] SRC   = $STARRY_SRC"
echo "[build_so] OUT   = $SO"
if [ "$STAGED" = "1" ]; then
  echo "[build_so] 路径非 ASCII → ASCII 暂存构建：$STAGE_ROOT"
  rm -rf "$BUILD_JNI"; mkdir -p "$BUILD_JNI"
  cp -a "$JNI"/. "$BUILD_JNI"/
  BUILD_MK="$BUILD_JNI/Android_hzdlq.mk"; BUILD_APP_MK="$BUILD_JNI/Application.mk"
else
  BUILD_MK="$MK"; BUILD_APP_MK="$APP_MK"
fi

CFG_HASH="$( (cat "$MK" "$APP_MK"; printf 'PROBE=%s\nTRACE=%s\nDIAG=%s\nABI=%s\n' \
  "${STARRY_HZDLQ_PROBE:-}" "${STARRY_TRACE:-}" "${STARRY_DIAG:-}" "$ABI") | hash256 )"
STAMP="$OBJ/.build_stamp.$ABI"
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
  APP_ABI="$ABI" \
  NDK_OUT="$(winpath "$BUILD_OUT")" \
  NDK_LIBS_OUT="$(winpath "$BUILD_LIBS")" \
  -j"$(ncpu)" ) || BUILD_RC=$?

NEW_O="$(find "$BUILD_OUT" -name '*.o' -newer "$T0" 2>/dev/null | head -1 || true)"
rm -f "$T0"
[ "$BUILD_RC" -eq 0 ] || { echo "ERROR: ndk-build rc=$BUILD_RC" >&2; exit 1; }

if [ "$STAGED" = "1" ]; then
  mkdir -p "$OUT_LIBS/$ABI"
  for f in "$BUILD_LIBS/$ABI"/*.so; do
    [ -f "$f" ] && cp -f "$f" "$OUT_LIBS/$ABI/$(basename "$f")"
  done
fi

[ -f "$SO" ] || { echo "ERROR: 构建未产出 $SO" >&2; exit 1; }

if [ -n "$NEW_O" ] && [ "$(md5f "$SO")" = "$SO_MD5_BEFORE" ]; then
  echo "ERROR: 本次构建产生了新 .o 但 $SO 字节未变 —— 旧 so 顶包嫌疑，禁止通过" >&2
  exit 1
fi

mkdir -p "$OBJ" && echo "$CFG_HASH" > "$STAMP"

# ---- 菜单串按字节校验（本轮点名单两项：①无冷却 ②投篮命中必进；多一项即越界）----
check_menu() {
  local s="$1" n
  n="$(LC_ALL=C grep -ac "$s" "$SO" 2>/dev/null || true)"
  [ -n "$n" ] || n=0
  [ "$n" -ge 1 ] || { echo "ERROR: $SO 不含菜单串「${s}」" >&2; exit 1; }
  echo "[check] 菜单串 OK: $s (x$n)"
}
check_menu "Toggle_无限技能无冷却"
check_menu "Toggle_投篮命中必进"
LC_ALL=C grep -aq '\[Hzdlq\]' "$SO" || { echo "ERROR: $SO 缺 [Hzdlq] 标签" >&2; exit 1; }
LC_ALL=C grep -aq 'hzdlq' "$SO" || { echo "ERROR: $SO 缺 game_id hzdlq" >&2; exit 1; }
LC_ALL=C grep -aq 'libil2cpp.so' "$SO" || { echo "ERROR: $SO 缺 libil2cpp.so 等待库名" >&2; exit 1; }
LC_ALL=C grep -aq 'get_realCooldownTime' "$SO" || { echo "ERROR: $SO 缺挂点方法名 get_realCooldownTime" >&2; exit 1; }
LC_ALL=C grep -aq 'PlayerSkillInputData' "$SO" || { echo "ERROR: $SO 缺挂点类名 PlayerSkillInputData" >&2; exit 1; }

echo "[build_so] done → $SO"
echo "[build_so] size = $(wc -c <"$SO" | tr -d ' ') B"
echo "[build_so] md5  = $(md5f "$SO")"
