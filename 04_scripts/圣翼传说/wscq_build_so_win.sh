#!/usr/bin/env bash
# 圣翼传说（com.aiyue.wscq）Windows/MSYS so 构建：Android_wscq.mk 私有注册表直编。
# 蓝本：04_scripts/圣翼传说/wscq_build_so.sh（mac）+ 04_scripts/弓箭传说2/gjc2_build_so_win.sh（Windows 平台适配）。
# 只做平台适配（ASCII 暂存 / Windows NDK make），原脚本的构建配置戳、链接活动保险、菜单串与挂点校验一条不减少。
# 产出：mod菜单/starry-mod-menu/libs_wscq/arm64-v8a/libstarry_magic.so
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$HERE/../.." && pwd)"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
JNI_DIR="$STARRY_SRC/app/src/main/jni"
OUT_LIBS="$STARRY_SRC/libs_wscq"
SO="$OUT_LIBS/arm64-v8a/libstarry_magic.so"
BUILD_ROOT="$NIXIANG/13_scratch/wscq_ndk"

die() { echo "ERROR: $*" >&2; exit 1; }
md5f() { if command -v md5 >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | awk '{print $1}'; fi; }
sha256f() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'; else shasum -a 256 "$1" | awk '{print $1}'; fi; }
filesize() { if stat -f %z "$1" >/dev/null 2>&1; then stat -f %z "$1"; else stat -c %s "$1"; fi; }
ncpu() { if command -v nproc >/dev/null 2>&1; then nproc; elif command -v sysctl >/dev/null 2>&1; then sysctl -n hw.ncpu 2>/dev/null || echo 4; else echo 4; fi; }
winpath() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }

resolve_ndk() {
  local cand
  for cand in "${ANDROID_NDK_HOME:-}" "${ANDROID_NDK_ROOT:-}"; do
    [ -n "$cand" ] && [ -d "$cand" ] && { printf '%s\n' "$cand"; return 0; }
  done
  if [ -n "${LOCALAPPDATA:-}" ]; then
    local root
    root="$(winpath "$LOCALAPPDATA")/Android/Sdk/ndk"
    for cand in 27.0.12077973 29.0.14033849; do
      [ -d "$root/$cand" ] && { printf '%s\n' "$root/$cand"; return 0; }
    done
  fi
  return 1
}

NDK_DIR="$(resolve_ndk || true)"
[ -n "$NDK_DIR" ] && [ -d "$NDK_DIR" ] || die "找不到 NDK（设 ANDROID_NDK_HOME）"
GNUMAKE="$NDK_DIR/prebuilt/windows-x86_64/bin/make.exe"
[ -x "$GNUMAKE" ] || die "缺 GNUMAKE: $GNUMAKE"
[ -d "$JNI_DIR" ] || die "缺 JNI 目录: $JNI_DIR"
[ -f "$JNI_DIR/Android_wscq.mk" ] || die "缺 Android_wscq.mk"
[ -f "$JNI_DIR/Application.mk" ] || die "缺 Application.mk"

# 仓库路径含中文「mod菜单」→ Windows clang 不认非 ASCII 路径：复制 jni 到工作区内纯 ASCII 暂存目录构建。
rm -rf "$BUILD_ROOT"
mkdir -p "$BUILD_ROOT/jni" "$BUILD_ROOT/obj" "$BUILD_ROOT/libs"
cp -a "$JNI_DIR"/. "$BUILD_ROOT/jni"/
BUILD_JNI="$BUILD_ROOT/jni"
BUILD_MK="$BUILD_JNI/Android_wscq.mk"
BUILD_APP_MK="$BUILD_JNI/Application.mk"
BUILD_OUT="$BUILD_ROOT/obj"
BUILD_LIBS="$BUILD_ROOT/libs"

CFG_HASH="$( (cat "$JNI_DIR/Android_wscq.mk" "$JNI_DIR/Application.mk"; \
  printf 'PROBE=%s\nTRACE=%s\nSMOKE=%s\n' "${STARRY_WSCQ_PROBE:-}" "${STARRY_TRACE:-}" "${WSCQ_SMOKE_ALL_ON:-}") \
  | sha256sum | awk '{print $1}')"
echo "$CFG_HASH" > "$BUILD_OUT/.build_stamp"
SO_MD5_BEFORE="none"
[ -f "$SO" ] && SO_MD5_BEFORE="$(md5f "$SO")"
T0="$(mktemp)"; touch "$T0"

echo "[build_so] NDK = $NDK_DIR"
echo "[build_so] stage = $BUILD_ROOT"
BUILD_RC=0
( cd "$BUILD_JNI" && \
  "$GNUMAKE" -O -f "$(winpath "$NDK_DIR/build/core/build-local.mk")" SHELL=cmd \
    NDK_PROJECT_PATH="$(winpath "$BUILD_JNI/../..")" \
    APP_BUILD_SCRIPT="$(winpath "$BUILD_MK")" \
    NDK_APPLICATION_MK="$(winpath "$BUILD_APP_MK")" \
    NDK_OUT="$(winpath "$BUILD_OUT")" \
    NDK_LIBS_OUT="$(winpath "$BUILD_LIBS")" \
    -j"$(ncpu)" ) || BUILD_RC=$?
NEW_O="$(find "$BUILD_OUT" -name '*.o' -newer "$T0" 2>/dev/null | head -1 || true)"
rm -f "$T0"
[ "$BUILD_RC" -eq 0 ] || die "ndk-build rc=$BUILD_RC"

BUILT_SO="$BUILD_LIBS/arm64-v8a/libstarry_magic.so"
[ -f "$BUILT_SO" ] || die "构建未产出 $BUILT_SO"
mkdir -p "$OUT_LIBS/arm64-v8a"
cp -f "$BUILT_SO" "$SO"
[ -f "$SO" ] || die "缺少 $SO"

# 链接活动保险：本次确有新 .o 但 so 字节没变 → 旧 so 顶包嫌疑
if [ -n "$NEW_O" ] && [ "$(md5f "$SO")" = "$SO_MD5_BEFORE" ]; then
  die "本次构建产生了新 .o 但 $SO 未变化——旧 so 顶包嫌疑，禁止通过"
fi

# 防呆：so 必须含本作菜单串（UTF-8 中文按字节搜）与 4 个实际挂点标签
check_str() {
  local s="$1" n
  n="$(LC_ALL=C grep -aF -c -- "$s" "$SO" 2>/dev/null || true)"
  [ -n "$n" ] || n=0
  [ "$n" -ge 1 ] || die "$SO 不含「${s}」（源码未编译或旧 so 混入）"
  echo "[check] OK: $s (x$n)"
}
for s in "SeekBar_伤害倍率_1_1000_1" "Toggle_玩家无敌" "Toggle_全屏攻击" \
         "EnemyGetHurt" "PlayerGetHurt" "PlayerFixed" "EnemyCtr2Fixed" \
         "[wscq]" "sycs"; do
  check_str "$s"
done
for bad in "[Gjc2]" "[Zmxy]" "[Cstjjs]" "[Dwct]"; do
  if LC_ALL=C grep -aF -q -- "$bad" "$SO" 2>/dev/null; then
    die "$SO 含其它游戏标签串 $bad"
  fi
done

echo "[build_so] done → $SO ($(md5f "$SO"), $(filesize "$SO") B)"
