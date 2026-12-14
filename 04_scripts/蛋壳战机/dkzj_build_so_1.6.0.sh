#!/usr/bin/env bash
# 蛋壳战机 国服 1.6.0 (vc71, taptap) — 星光 native 构建（tag=dkzj，DkzjMod 的 1.6.0 锚点表）。
#
# 与 1.2.1 构建脚本的差异：
#   Android_dkzj160.mk（-DDKZJ_TARGET_1_6_0），输出 libs_dkzj160 / obj_dkzj160；
#   ChangeHp hook 改为 2 参（HurtAttackerType）且不再安装 EntityHero.ChangeHp。
#
# 跨机注意：NDK r27 在非 ASCII 路径下会输出失败 ⇒ 自动 stage 到 $STARRY_STAGE
# （默认 13_scratch/dkzj160_stage：纯 ASCII 且在工作区内）。
#
# 用法：bash 04_scripts/蛋壳战机/dkzj_build_so_1.6.0.sh
set -euo pipefail

NIXIANG="$(cd "$(dirname "$0")/../.." && pwd)"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
JNI="$STARRY_SRC/app/src/main/jni"
OUT_LIBS="$STARRY_SRC/libs_dkzj160"
SO="$OUT_LIBS/arm64-v8a/libstarry_magic.so"

md5_of() { if md5 -q /dev/null >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | cut -d' ' -f1; fi; }
sha256_stdin() { if shasum -a 256 /dev/null >/dev/null 2>&1; then shasum -a 256 | awk '{print $1}'; else sha256sum | cut -d' ' -f1; fi; }
size_of() { stat -c '%s' "$1" 2>/dev/null || stat -f '%z' "$1"; }
ncpu() { nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 8; }

NDK="${ANDROID_NDK_HOME:-}"
if [ -z "$NDK" ]; then
  for c in "$HOME/Library/Android/sdk/ndk/27.0.12077973" \
           "${LOCALAPPDATA:-}/Android/Sdk/ndk/27.0.12077973" \
           "/c/Users/Administrator/AppData/Local/Android/Sdk/ndk/27.0.12077973"; do
    if [ -d "$c" ]; then NDK="$c"; break; fi
  done
fi
[ -n "$NDK" ] && [ -d "$NDK" ] || { echo "ERROR: NDK not found (set ANDROID_NDK_HOME)" >&2; exit 1; }
NDK_BUILD="$NDK/ndk-build"
[ -x "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build.cmd"
[ -e "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }

for f in "$JNI/Android_dkzj160.mk" "$JNI/Games/DkzjMod.cpp" "$JNI/Games/DkzjMod.h" "$JNI/Games/DkzjEntry.cpp"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
LC_ALL=C grep -q -- "-DDKZJ_TARGET_1_6_0" "$JNI/Android_dkzj160.mk" \
  || { echo "ERROR: Android_dkzj160.mk 缺 -DDKZJ_TARGET_1_6_0（会误用旧锚点）" >&2; exit 1; }
LC_ALL=C grep -q -- "kFileEntityCharacterChangeHp = 0x7166970" "$JNI/Games/DkzjMod.cpp" \
  || { echo "ERROR: DkzjMod.cpp 缺 1.6.0 锚点表" >&2; exit 1; }

CFG_HASH="$( (cat "$JNI/Android_dkzj160.mk" "$JNI/Application.mk" \
  "$JNI/Games/DkzjMod.cpp" "$JNI/Games/DkzjMod.h" "$JNI/Games/DkzjEntry.cpp"; \
  printf 'TRACE=%s\n' "${STARRY_TRACE:-}") | sha256_stdin)"

if [ -z "${STARRY_BUILD_EPOCH:-}" ]; then
  STARRY_BUILD_EPOCH="$(git -C "$NIXIANG" log -1 --format=%ct 2>/dev/null | tr -cd '0-9')"
fi
[ -n "${STARRY_BUILD_EPOCH:-}" ] || { echo "ERROR: 取不到 git commit 时间，请显式传 STARRY_BUILD_EPOCH" >&2; exit 1; }
export STARRY_BUILD_EPOCH
echo "[build_so 1.6.0-cn] STARRY_BUILD_EPOCH=$STARRY_BUILD_EPOCH"

NONASCII=""
FRESH_BUILD=0
LC_ALL=C; case "$NIXIANG" in *[!-~]*) NONASCII=1 ;; esac; unset LC_ALL
if [ -n "$NONASCII" ] && [ "$(uname -s)" != "Darwin" ]; then
  STAGE="${STARRY_STAGE:-$NIXIANG/13_scratch/dkzj160_stage}"
  echo "[stage] 仓库路径含非 ASCII → 在 $STAGE 编译 jni 树"
  rm -rf "$STAGE"; mkdir -p "$STAGE/jni"
  FRESH_BUILD=1
  ( cd "$JNI" && tar -cf - . ) | ( cd "$STAGE/jni" && tar -xf - )
  BUILD_JNI="$STAGE/jni"
  OBJ="$STAGE/obj"
  LIBS="$STAGE/libs"
  STAMP="$OBJ/.build_stamp"
  if [ -f "$STAMP" ] && [ "$(cat "$STAMP" 2>/dev/null)" != "$CFG_HASH" ]; then
    echo "[stamp] 构建配置变化 → 清 obj 强制全量重编"; rm -rf "$OBJ"
  fi
else
  BUILD_JNI="$JNI"
  OBJ="$STARRY_SRC/obj_dkzj160"
  LIBS="$OUT_LIBS"
  STAMP="$OBJ/.build_stamp"
  if [ -f "$STAMP" ] && [ "$(cat "$STAMP" 2>/dev/null)" != "$CFG_HASH" ]; then
    echo "[stamp] 构建配置变化 → 清 obj_dkzj160 强制全量重编"; rm -rf "$OBJ"; FRESH_BUILD=1
  fi
fi

SO_MD5_BEFORE="$(md5_of "$SO" 2>/dev/null || echo none)"
T0="$(mktemp)"; touch "$T0"
BUILD_RC=0
"$NDK_BUILD" -C "$BUILD_JNI" \
  NDK_PROJECT_PATH="$(cd "$BUILD_JNI/../.." && pwd)" \
  APP_BUILD_SCRIPT="./Android_dkzj160.mk" \
  NDK_APPLICATION_MK="./Application.mk" \
  NDK_OUT="$OBJ" \
  NDK_LIBS_OUT="$LIBS" \
  -j"$(ncpu)" || BUILD_RC=$?
NEW_O="$(find "$OBJ" -name '*.o' -newer "$T0" 2>/dev/null | head -1)"
rm -f "$T0"
[ "$BUILD_RC" -eq 0 ] || { echo "ERROR: ndk-build rc=$BUILD_RC" >&2; exit 1; }

BUILT="$LIBS/arm64-v8a/libstarry_magic.so"
[ -f "$BUILT" ] || { echo "ERROR: build produced no $BUILT" >&2; exit 1; }
if [ "$BUILT" != "$SO" ]; then
  mkdir -p "$OUT_LIBS/arm64-v8a"
  cp -f "$BUILT" "$SO"
  echo "[stage] 产物回填 → $SO"
fi
[ -f "$SO" ] || { echo "ERROR: missing $SO" >&2; exit 1; }

# 全量重编（stage 新建 / obj 被清）时产物与上次逐字节相同是正常的（可复现），
# 只有增量编译「有新 .o 但 so 没变」才怀疑旧 so 顶包。
if [ "$FRESH_BUILD" -eq 0 ] && [ -n "$NEW_O" ] && [ "$(md5_of "$SO")" = "$SO_MD5_BEFORE" ]; then
  echo "ERROR: 本次构建产生了新 .o 但 $SO 未变化——旧 so 顶包嫌疑" >&2
  exit 1
fi
mkdir -p "$OBJ" && echo "$CFG_HASH" > "$STAMP"

for s in "Category_功能" "Slider_攻击倍率:1:100:1" "Toggle_上帝模式" \
         "Toggle_偷盗技能" "Toggle_免广告"; do
  HIT="$(LC_ALL=C grep -ac "$s" "$SO" || true)"
  [ "${HIT:-0}" -ge 1 ] || { echo "ERROR: $SO 不含菜单串 $s" >&2; exit 1; }
done
for tag in "dkzj" "[dkzj]"; do
  HIT="$(LC_ALL=C grep -ac "$tag" "$SO" || true)"
  [ "${HIT:-0}" -ge 1 ] || { echo "ERROR: $SO 不含标签 $tag" >&2; exit 1; }
done
HIT="$(LC_ALL=C grep -ac "dkzjsf" "$SO" || true)"
[ "${HIT:-0}" -eq 0 ] || { echo "ERROR: $SO 含私服 game_id dkzjsf（串包）" >&2; exit 1; }
for bad in "Toggle_宝箱全拿" "Toggle_拿全部技能" "Slider_伤害倍率:1:10:1" "Toggle_立即胜利"; do
  HIT="$(LC_ALL=C grep -ac "$bad" "$SO" || true)"
  [ "${HIT:-0}" -eq 0 ] || { echo "ERROR: $SO 含越界菜单串 $bad" >&2; exit 1; }
done

echo "[build_so 1.6.0-cn] target=DKZJ_TARGET_1_6_0 (国服 vc71)"
echo "[build_so 1.6.0-cn] so   = $SO"
echo "[build_so 1.6.0-cn] md5  = $(md5_of "$SO")"
echo "[build_so 1.6.0-cn] size = $(size_of "$SO")"
