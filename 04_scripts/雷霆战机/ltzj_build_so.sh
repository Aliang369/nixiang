#!/usr/bin/env bash
# ================================================================
#  雷霆战机 (com.a5game.ltzj.jj 1.30.5) — 战斗 so 构建（mac，modern 注册表版）
#
#  口径（2026-12-01 菜单换新，游戏本体不变）：
#   · 直编私有 Android_ltzj.mk（不切共享 Android.mk；Main/GameConfig/公共 mk 零改动）
#   · 源码三件套零改动（ModEntry.h 自 1.30.5 交付以来无 diff）
#   · 仓库路径含中文（mod菜单）⇒ ASCII 暂存 13_scratch/ltzj_ndk 构建，产物拷回 jniLibs
#
#  防呆：
#   1 NDK_OUT / NDK_LIBS_OUT 用绝对路径（相对路径会落到 app/ 下 → 假成功）
#   2 obj stamp：mk / Application.mk / 开关变化 → 清 obj 全量重编
#   3 链接活动保险：有新 .o 但 so 字节未变 = 旧 so 顶包 → FAIL
#   4 so 归属断言：必须含 "[Ltzj]" 日志前缀 + 导出 JNI_OnLoad（防别的游戏的 so 顶包）
#   5 emutls 自检：llvm-nm -D --undefined-only 不得出现 __emutls_get_address
#
#  用法: bash 04_scripts/雷霆战机/ltzj_build_so.sh
#  产物: 13_scratch/ltzj_stage/libs/arm64-v8a/libstarry_magic.so（并拷回 jniLibs）
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
SRC="$NIXIANG/mod菜单/starry-mod-menu"
JNI="$SRC/app/src/main/jni"
STAGE_ROOT="$NIXIANG/13_scratch/ltzj_ndk"
STAGE_LIBS="$NIXIANG/13_scratch/ltzj_stage/libs"
OUT_JNILIBS="$SRC/app/src/main/jniLibs/arm64-v8a"
MK="Android_ltzj.mk"
TAG="ltzj"

md5f() { if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}'; else md5 -q "$1"; fi; }
hash256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum | awk '{print $1}'; else shasum -a 256 | awk '{print $1}'; fi; }
ncpu() { sysctl -n hw.ncpu 2>/dev/null || echo 8; }

NDK=""
for cand in "${ANDROID_NDK_HOME:-}" "$HOME/Library/Android/sdk/ndk/27.0.12077973" "$HOME/Library/Android/sdk/ndk/26.1.10909125"; do
  [ -n "$cand" ] && [ -x "$cand/ndk-build" ] && { NDK="$cand"; break; }
done
[ -n "$NDK" ] || { echo "ERROR: 找不到含 ndk-build 的 NDK" >&2; exit 1; }
[ -f "$JNI/$MK" ] || { echo "ERROR: 缺 $JNI/$MK" >&2; exit 1; }

echo "[so] NDK = $NDK"
rm -rf "$STAGE_ROOT"
mkdir -p "$STAGE_ROOT"
cp -a "$JNI" "$STAGE_ROOT/jni"
rm -rf "$STAGE_ROOT/jni/obj"* "$STAGE_ROOT/jni/libs"*

# obj stamp：配置变化即全量重编（暂存目录每次重建，靠 stamp 只是双保险）
CFG_HASH="$( (cat "$JNI/$MK" "$JNI/Application.mk"; printf 'TRACE=%s\nDIAG=%s\n' "${STARRY_TRACE:-}" "${STARRY_DIAG:-}") | hash256 )"
mkdir -p "$STAGE_ROOT/obj"
echo "$CFG_HASH" > "$STAGE_ROOT/obj/.build_stamp"

SO_OLD="$OUT_JNILIBS/libstarry_magic.so"
SO_MD5_BEFORE="none"
[ -f "$SO_OLD" ] && SO_MD5_BEFORE="$(md5f "$SO_OLD")"
echo "[so] 旧 jniLibs so md5 = $SO_MD5_BEFORE"

( cd "$STAGE_ROOT/jni" && "$NDK/ndk-build" \
    NDK_PROJECT_PATH="$STAGE_ROOT" \
    APP_BUILD_SCRIPT="$STAGE_ROOT/jni/$MK" \
    NDK_APPLICATION_MK="$STAGE_ROOT/jni/Application.mk" \
    NDK_OUT="$STAGE_ROOT/obj" \
    NDK_LIBS_OUT="$STAGE_ROOT/libs" \
    -j"$(ncpu)" ) 2>&1 | tail -25

SO="$STAGE_ROOT/libs/arm64-v8a/libstarry_magic.so"
[ -f "$SO" ] || { echo "ERROR: 未产出 $SO" >&2; exit 1; }

SO_MD5="$(md5f "$SO")"
[ "$SO_MD5" != "$SO_MD5_BEFORE" ] || { echo "ERROR: so 字节与旧包一致 = 旧 so 顶包，检查是否真的编到新源码" >&2; exit 1; }

# 归属断言（防拿错游戏 so）：GameMod_Get 是 hidden 符号（-fvisibility=hidden，框架进程内调用），
# 动态符号表里查不到 ⇒ 用日志前缀 "[Ltzj]" + 入口符号 Starry_CaveBoot/JNI_OnLoad 断言
LC_ALL=C grep -aq '\[Ltzj\]' "$SO" || { echo "ERROR: so 内无 [Ltzj] 日志标识（疑似别的游戏的 so）" >&2; exit 1; }
NM="$NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-nm"
if [ -x "$NM" ]; then
  "$NM" -D --defined-only "$SO" | grep -q " JNI_OnLoad\$" \
    || { echo "ERROR: so 无导出 JNI_OnLoad（加载后不会挂菜单）" >&2; exit 1; }
  if "$NM" -D --undefined-only "$SO" | grep -q "__emutls_get_address"; then
    echo "ERROR: so 仍依赖 __emutls_get_address（-fno-emulated-tls 失效）" >&2; exit 1
  fi
fi

mkdir -p "$OUT_JNILIBS" "$(dirname "$SO")"
cp -f "$SO" "$OUT_JNILIBS/libstarry_magic.so"
echo "[so] done  size=$(wc -c <"$SO" | tr -d ' ') B  md5=$SO_MD5  sha256=$(shasum -a 256 "$SO" | awk '{print $1}')"
