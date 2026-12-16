#!/usr/bin/env bash
# 蓝本：04_scripts/弓箭传说2/gjc2_build_so.sh；本文件只做平台适配，原脚本的断言、
# 门禁、逐条目审计一条不减少；平台差异用 WIN: 注释标出。
# 产出：mod菜单/starry-mod-menu/libs_gjc2/arm64-v8a/libstarry_magic.so
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=gjc2_win_common.sh
. "$HERE/gjc2_win_common.sh"

MK="$JNI_DIR/Android_gjc2.mk"
APP_MK="$JNI_DIR/Application.mk"
SO="$OUT_LIBS/arm64-v8a/libstarry_magic.so"
OBJ="$STARRY_SRC/obj_gjc2"

[ -f "$MK" ] || { echo "ERROR: 缺 $MK" >&2; exit 1; }
[ -f "$APP_MK" ] || { echo "ERROR: 缺 $APP_MK" >&2; exit 1; }
[ -n "$NDK_DIR" ] && [ -d "$NDK_DIR" ] || { echo "ERROR: 找不到 NDK" >&2; exit 1; }

ndk_build() {
  if [ -x "$NDK_DIR/ndk-build" ]; then
    "$NDK_DIR/ndk-build" "$@"
  else
    "$NDK_DIR/prebuilt/windows-x86_64/bin/make.exe" -O \
      -f "$NDK_DIR/build/core/build-local.mk" SHELL=cmd "$@"
  fi
}

if [ -z "${STARRY_BUILD_EPOCH:-}" ]; then
  STARRY_BUILD_EPOCH="$(git -C "$NIXIANG" log -1 --format=%ct 2>/dev/null | tr -cd '0-9' || true)"
  [ -n "$STARRY_BUILD_EPOCH" ] || STARRY_BUILD_EPOCH="$(date +%s)"
fi
export STARRY_BUILD_EPOCH
echo "[build_so] NDK   = $NDK_DIR"
echo "[build_so] epoch = $STARRY_BUILD_EPOCH"

# WIN: 仓库路径含中文 → 在 ASCII 暂存目录构建后拷回（Windows clang 不认非 ASCII 路径）
BUILD_JNI="$JNI_DIR"; BUILD_OUT="$OBJ"; BUILD_LIBS="$OUT_LIBS"; STAGED=0
NONASCII="$(printf '%s' "$JNI_DIR" | LC_ALL=C tr -d '\000-\177' | wc -c | tr -d ' ')"
if [ "$NONASCII" != "0" ]; then
  STAGE_ROOT="$BUILD_ROOT/so"
  BUILD_JNI="$STAGE_ROOT/jni"; BUILD_OUT="$STAGE_ROOT/obj"; BUILD_LIBS="$STAGE_ROOT/libs"
  STAGED=1
  echo "[build_so] 路径非 ASCII → ASCII 暂存构建：$STAGE_ROOT"
  rm -rf "$STAGE_ROOT"
  mkdir -p "$BUILD_JNI"
  cp -a "$JNI_DIR"/. "$BUILD_JNI"/
fi
BUILD_MK="$BUILD_JNI/Android_gjc2.mk"
BUILD_APP_MK="$BUILD_JNI/Application.mk"

CFG_HASH="$( (cat "$MK" "$APP_MK"; printf 'TRACE=%s\n' "${STARRY_TRACE:-}") | (sha256sum 2>/dev/null || shasum -a 256) | awk '{print $1}')"
STAMP="$OBJ/.build_stamp"
if [ -f "$STAMP" ] && [ "$(cat "$STAMP" 2>/dev/null)" != "$CFG_HASH" ]; then
  echo "[stamp] 构建配置变化（mk）→ 清 obj 强制全量重编"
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
  NDK_OUT="$(winpath "$BUILD_OUT")" \
  NDK_LIBS_OUT="$(winpath "$BUILD_LIBS")" \
  -j"$(ncpu)" ) || BUILD_RC=$?

NEW_O="$(find "$BUILD_OUT" -name '*.o' -newer "$T0" 2>/dev/null | head -1 || true)"
rm -f "$T0"
[ "$BUILD_RC" -eq 0 ] || { echo "ERROR: ndk-build rc=$BUILD_RC" >&2; exit 1; }

if [ "$STAGED" = "1" ]; then
  mkdir -p "$OUT_LIBS/arm64-v8a"
  for f in "$BUILD_LIBS/arm64-v8a"/*.so; do
    [ -f "$f" ] && cp -f "$f" "$OUT_LIBS/arm64-v8a/$(basename "$f")"
  done
fi

[ -f "$SO" ] || { echo "ERROR: 构建未产出 $SO" >&2; exit 1; }

# WIN: 链接活动保险（新 .o 但 so 不变 = 旧 so 顶包）
if [ -n "$NEW_O" ] && [ "$(md5f "$SO")" = "$SO_MD5_BEFORE" ]; then
  echo "ERROR: 本次构建产生了新 .o 但 $SO 未变化——旧 so 顶包嫌疑，禁止通过" >&2
  exit 1
fi
mkdir -p "$OBJ" && echo "$CFG_HASH" > "$STAMP"

check_str() {
  local s="$1" n
  n="$(LC_ALL=C grep -aF -c -- "$s" "$SO" 2>/dev/null || true)"
  [ -n "$n" ] || n=0
  [ "$n" -ge 1 ] || { echo "ERROR: $SO 不含「${s}」——源码未编译进去或旧 so 混入" >&2; exit 1; }
  echo "[check] OK: $s (x$n)"
}
for s in "Category_战斗" "Toggle_拿全部技能" "Toggle_玩家隐身" "Toggle_全屏攻击" "gjc2" "gjcs2" "[Gjc2]"; do
  check_str "$s"
done
for bad in "Category_国际版战斗" "Toggle_国际_偷全部技能" "Slider_伤害倍率:1:10:1" "Toggle_上帝模式" "gjc2intl"; do
  if LC_ALL=C grep -aF -q -- "$bad" "$SO" 2>/dev/null; then
    echo "ERROR: $SO 含其它游戏/国际版串 $bad" >&2
    exit 1
  fi
done

echo "[build_so] done → $SO ($(md5f "$SO"), $(filesize "$SO") B)"
