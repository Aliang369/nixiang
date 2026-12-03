#!/usr/bin/env bash
# ================================================================
#  zspms_feat_build.sh — 只编「功能 so」（不动 APK，不重打 2.1 GB 包）
#
#  用法:
#    bash 04_scripts/战双帕弥什/zspms_feat_build.sh            # 自动递增版本 v1/v2/v3...
#    bash 04_scripts/战双帕弥什/zspms_feat_build.sh --ver 7     # 指定版本
#    bash 04_scripts/战双帕弥什/zspms_feat_build.sh --clean     # 先清 obj 再编（改头文件/换 STL 时）
#
#  产物: 13_scratch/zspms_menu_stage/feat/zspms_feat_vN.so  （纯 ASCII 路径）
#  构建: NDK r27c，c++_static，arm64-v8a（雷电进程跑的是 houdini 转译的 arm64）
#  obj : 13_scratch/zspms_feat_ndk/{obj,libs}  （不碰 app/src 下的共享 obj_*）
#
#  为什么版本化文件名: 同路径 dlopen 会命中已加载的旧实例（entry 不会再跑），
#  换实现必须换文件名 —— 见 10_docs/战双帕弥什/功能开发交接.md §4 第 6 条。
#
#  边界: 只跑 ndk-build + 拷贝 + 符号自检；不 adb、不装机、不碰 APK。
#  bash 3.2 兼容（不用 mapfile / 关联数组 / local -n / 变量大小写展开）
# ================================================================
# script-policy: {"purpose":"战双帕弥什功能 so 独立编译（热装载通道用）","inputs":"jni/Games/zspms_feat.cpp","outputs":"13_scratch/zspms_menu_stage/feat/zspms_feat_vN.so","boundary":"只编 so，不动 APK/底座","evidence":"第五轮调试通道"}
set -uo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
[ -n "${NIXIANG_ROOT:-}" ] && ROOT="$NIXIANG_ROOT"

JNI="$ROOT/mod菜单/starry-mod-menu/app/src/main/jni"
STAGE="$ROOT/13_scratch/zspms_menu_stage/feat"
OBJROOT="$ROOT/13_scratch/zspms_feat_ndk"
NDK="$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c/ndk-build.cmd"
NM="$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-nm.exe"
SERIAL="${ZSPMS_SERIAL:-emulator-5554}"
PKG="${ZSPMS_PKG:-com.kurogame.haru.hero}"

VER=""
CLEAN=0

usage() { sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; }
die() { echo "✗ FAIL  $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --ver) VER="${2:-}"; [ -n "$VER" ] || die "--ver 需要参数"; shift 2 ;;
    --clean) CLEAN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) die "未知参数: $1" ;;
  esac
done

[ -f "$JNI/Games/zspms_feat.cpp" ] || die "源文件缺失: $JNI/Games/zspms_feat.cpp"
[ -f "$JNI/Android_zspms_feat.mk" ] || die "mk 缺失: $JNI/Android_zspms_feat.mk"
[ -f "$NDK" ] || die "ndk-build 缺失: $NDK"

mkdir -p "$STAGE"

# ---- 版本号：本地已有 so 与设备 code_cache 里的取最大 +1（防 dlopen 命中旧实例）----
max_num() {
  local max="$1" tok num
  shift
  for tok in "$@"; do
    num="$(printf '%s' "$tok" | sed -n 's/.*zspms_feat_v\([0-9][0-9]*\).so/\1/p')"
    [ -n "$num" ] || continue
    [ "$num" -gt "$max" ] && max="$num"
  done
  printf '%s' "$max"
}

if [ -z "$VER" ]; then
  LOCAL_MAX=0
  for f in "$STAGE"/zspms_feat_v*.so; do
    [ -f "$f" ] || continue
    LOCAL_MAX="$(max_num "$LOCAL_MAX" "$f")"
  done
  DEV_MAX=0
  if command -v adb >/dev/null 2>&1; then
    DEVLIST="$(adb -s "$SERIAL" shell "su -c 'ls /data/data/$PKG/code_cache/starry/'" 2>/dev/null || true)"
    if [ -n "$DEVLIST" ]; then
      DEV_MAX="$(max_num 0 $DEVLIST)"
    fi
  fi
  MAX="$LOCAL_MAX"
  [ "$DEV_MAX" -gt "$MAX" ] && MAX="$DEV_MAX"
  VER=$((MAX + 1))
fi

case "$VER" in ''|*[!0-9]*) die "--ver 必须是整数: $VER" ;; esac

echo "== 构建 zspms_feat v$VER (arm64-v8a, c++_static) =="
[ "$CLEAN" = "1" ] && rm -rf "$OBJROOT/obj" "$OBJROOT/libs"

cd "$JNI" || die "进不了 jni 目录"
LOG="$STAGE/build_v$VER.log"
"$NDK" NDK_PROJECT_PATH=../.. \
  APP_BUILD_SCRIPT=./Android_zspms_feat.mk \
  NDK_APPLICATION_MK=./Application_zspms_feat.mk \
  NDK_OUT=../../../../../../13_scratch/zspms_feat_ndk/obj \
  NDK_LIBS_OUT=../../../../../../13_scratch/zspms_feat_ndk/libs \
  FV="FV$VER" -j8 > "$LOG" 2>&1
RC=$?
if [ "$RC" != "0" ]; then
  echo "✗ FAIL  ndk-build rc=${RC}（日志尾 20 行如下）" >&2
  tail -20 "$LOG" >&2
  exit 1
fi

BUILT="$OBJROOT/libs/arm64-v8a/libzspms_feat.so"
[ -f "$BUILT" ] || die "构建产物缺失: $BUILT"
OUT="$STAGE/zspms_feat_v$VER.so"
cp -f "$BUILT" "$OUT" || die "拷贝失败"

# ---- 符号自检：入口必须导出，且不能有 emutls 依赖 ----
SYMS=""
[ -x "$NM" ] && SYMS="$("$NM" -D --defined-only "$OUT" 2>/dev/null || true)"
MISS=""
for s in zspms_feat_entry zspms_patch_entry zspms_feat_unload; do
  printf '%s' "$SYMS" | grep -q " $s\$" || MISS="$MISS $s"
done
[ -n "$MISS" ] && die "导出符号缺失:$MISS"

EMUTLS=""
[ -x "$NM" ] && EMUTLS="$("$NM" -D --undefined-only "$OUT" 2>/dev/null | grep -i emutls || true)"
[ -n "$EMUTLS" ] && die "出现 emutls 依赖（dlopen 会失败）: $EMUTLS"

SZ="$(wc -c < "$OUT" | tr -d ' ')"
echo "✓ 产物  $OUT  (${SZ} B)"
echo "  下一步: bash 04_scripts/战双帕弥什/zspms_feat_push.sh v$VER"
