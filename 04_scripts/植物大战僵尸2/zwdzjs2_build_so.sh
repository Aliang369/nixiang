#!/usr/bin/env bash
# 植物大战僵尸2 4.3.0 TapTap — 星光菜单 native 构建
# 产物：mod菜单/starry-mod-menu/libs_zwdzjs2/arm64-v8a/libstarry_magic.so
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
STARRY="$NIXIANG/mod菜单/starry-mod-menu"
JNI="$STARRY/app/src/main/jni"
MK="$JNI/Android_zwdzjs2.mk"
APP_MK="$JNI/Application.mk"
OBJ="$STARRY/obj_zwdzjs2"
LIBS="$STARRY/libs_zwdzjs2"
SO="$LIBS/arm64-v8a/libstarry_magic.so"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}"
NDK_BUILD="$NDK/ndk-build"

hash256() {
  if command -v sha256sum >/dev/null 2>&1; then sha256sum | awk '{print $1}';
  else shasum -a 256 | awk '{print $1}'; fi
}
md5f() {
  if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}';
  else md5 -q "$1"; fi
}
ncpu() {
  if command -v nproc >/dev/null 2>&1; then nproc;
  else sysctl -n hw.ncpu 2>/dev/null || echo 4; fi
}

[[ -x "$NDK_BUILD" ]] || { echo "ERROR: ndk-build 不存在: $NDK_BUILD" >&2; exit 1; }
[[ -f "$MK" ]] || { echo "ERROR: 缺私有 mk: $MK" >&2; exit 1; }
[[ -f "$APP_MK" ]] || { echo "ERROR: 缺 Application.mk: $APP_MK" >&2; exit 1; }

CFG_HASH="$( (cat "$MK" "$APP_MK"; printf 'TRACE=%s\nDIAG=%s\n' "${STARRY_TRACE:-}" "${STARRY_DIAG:-}") | hash256 )"
STAMP="$OBJ/.build_stamp"
if [[ -f "$STAMP" && "$(cat "$STAMP" 2>/dev/null)" != "$CFG_HASH" ]]; then
  echo "[stamp] 构建配置变化 → 清 obj"
  rm -rf "$OBJ" "$LIBS"
fi

SO_BEFORE="none"
[[ -f "$SO" ]] && SO_BEFORE="$(md5f "$SO")"
T0="$(mktemp)"
trap 'rm -f "$T0"' EXIT
touch "$T0"

(cd "$JNI" && "$NDK_BUILD" \
  NDK_PROJECT_PATH="$STARRY/app" \
  APP_BUILD_SCRIPT="$MK" \
  NDK_APPLICATION_MK="$APP_MK" \
  NDK_OUT="$OBJ" \
  NDK_LIBS_OUT="$LIBS" \
  -j"$(ncpu)")

[[ -f "$SO" ]] || { echo "ERROR: 未产出 $SO" >&2; exit 1; }

NEW_O="$(find "$OBJ" -name '*.o' -newer "$T0" 2>/dev/null | head -1 || true)"
if [[ -n "$NEW_O" && "$(md5f "$SO")" == "$SO_BEFORE" ]]; then
  echo "ERROR: 有新 .o 但 so 未变化，疑似旧 so 顶包" >&2
  exit 1
fi

mkdir -p "$OBJ"
printf '%s\n' "$CFG_HASH" > "$STAMP"

check_bytes() {
  local needle="$1" min="${2:-1}" n
  n="$(LC_ALL=C grep -a -c "$needle" "$SO" 2>/dev/null || true)"
  [[ -n "$n" ]] || n=0
  [[ "$n" -ge "$min" ]] || {
    echo "ERROR: so 缺字节串: $needle (count=$n, want>=$min)" >&2
    exit 1
  }
  echo "[check] $needle x$n"
}

check_bytes 'Toggle_无限阳光' 1
check_bytes 'Toggle_放置无CD' 1
check_bytes '\[Zwdzjs2\]' 1
check_bytes 'libSrc\.so' 1
check_bytes 'zwdzjs2' 1

if LC_ALL=C grep -a -q 'Toggle_秒杀' "$SO" ||
   LC_ALL=C grep -a -q 'Toggle_无敌' "$SO"; then
  echo "ERROR: so 残留其它游戏的菜单串" >&2
  exit 1
fi

NM="$NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-nm"
if [[ -x "$NM" ]]; then
  "$NM" -D --defined-only "$SO" | grep -q 'JNI_OnLoad' \
    || { echo "ERROR: so 未导出 JNI_OnLoad" >&2; exit 1; }
fi

echo "so=$SO"
echo "size=$(stat -f '%z' "$SO")"
echo "md5=$(md5f "$SO")"
echo "sha256=$(hash256 < "$SO")"
