#!/usr/bin/env bash
# ============================================================
#  build_fsald_so.sh — 封神阿拉德 (com.achao.ald.dev, Unity5.6.3f1 Mono, v7a) 隔离构建冒烟
#
#  归属：框架接入阶段（fsald-framework）独占；玩法与其它私有脚本归主执行者。
#  产物：13_scratch/fsald_framework/{obj,libs}/armeabi-v7a/libstarry_magic.so
#
#  铁律（本脚本自查）：
#    · 构建输出只在工作区纯 ASCII 隔离路径，绝不写共享 obj_*/libs_*/
#    · 绝不覆盖 app/src/main/jniLibs/**（那里是其它游戏在用 so）→ 构建前后整树哈希必须相同
#    · 共享 jni 只读：tar 拷贝到隔离 stage 后构建，共享树不得出现白名单外改动
#  用法：bash 04_scripts/封神阿拉德/build_fsald_so.sh
# ============================================================
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../_common/env.sh"

ROOT="$NIXIANG_ROOT"
STAR="$ROOT/mod菜单/starry-mod-menu"
SRC="$STAR/app/src/main/jni"
JLIBS="$STAR/app/src/main/jniLibs"
STAGE="$ROOT/13_scratch/fsald_framework"
ABI="armeabi-v7a"

NDK="${ANDROID_NDK_HOME:-$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c}"
NDKB="$NDK/ndk-build"
[ -f "$NDKB" ] || NDKB="$NDK/ndk-build.cmd"
[ -f "$NDKB" ] || { echo "ERROR: 找不到 ndk-build（${NDK}）" >&2; exit 1; }
LLVM="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin"

hash_tree() {  # 目录整树指纹（路径+md5）
  if [ -d "$1" ]; then
    ( cd "$1" && find . -type f -print0 | sort -z | xargs -0 md5sum ) 2>/dev/null | md5sum | awk '{print $1}'
  else
    echo "absent"
  fi
}

JL_BEFORE="$(hash_tree "$JLIBS")"

echo "== 1/5 隔离 stage（只读拷贝共享 jni，排除历史残留）=="
rm -rf "$STAGE/jni" "$STAGE/obj" "$STAGE/libs"
mkdir -p "$STAGE/jni" "$STAGE/obj" "$STAGE/libs"
( cd "$SRC" && tar -cf - --exclude=13_scratch --exclude='*.bak' . ) | ( cd "$STAGE/jni" && tar -xf - )
echo "   stage = $STAGE/jni"

echo "== 2/5 ndk-build（APP_ABI=$ABI 走命令行覆盖 Application.mk）=="
"$NDKB" -C "$(nixiang_win_path "$STAGE/jni")" -B NDK_PROJECT_PATH=. \
  APP_BUILD_SCRIPT=Android_fsald.mk NDK_APPLICATION_MK=Application.mk \
  APP_ABI="$ABI" \
  NDK_OUT="$(nixiang_win_path "$STAGE/obj")" \
  NDK_LIBS_OUT="$(nixiang_win_path "$STAGE/libs")" -j4

SO="$STAGE/libs/$ABI/libstarry_magic.so"
[ -f "$SO" ] || { echo "ERROR: 未产出 $SO" >&2; exit 1; }

echo "== 3/5 ELF / NEEDED / 未解析符号 =="
"$LLVM/llvm-readelf.exe" -h "$SO" | grep -E 'Class:|Machine:|Type:'
echo "-- NEEDED --"
"$LLVM/llvm-readelf.exe" -d "$SO" | grep -E 'NEEDED' || echo "   (no NEEDED)"
echo -n "-- undefined emutls (期望 0): "
"$LLVM/llvm-nm.exe" -D --undefined-only "$SO" | grep -ac emutls || true
echo -n "-- 未解析符号总数: "
"$LLVM/llvm-nm.exe" -D --undefined-only "$SO" | wc -l

echo "== 4/5 字节自检（tag / game_id）=="
echo -n "   'Fsald' 命中: "; LC_ALL=C grep -ac 'Fsald' "$SO" || true
echo -n "   'fsald' 命中: "; LC_ALL=C grep -ac 'fsald' "$SO" || true
echo "-- 指纹 --"
ls -l "$SO" | awk '{print "   size =", $5}'
sha256sum "$SO" | awk '{print "   sha256 =", $1}'

echo "== 5/5 共享树未被写入 =="
JL_AFTER="$(hash_tree "$JLIBS")"
[ "$JL_BEFORE" = "$JL_AFTER" ] || { echo "ERROR: 共享 jniLibs 被改动（${JL_BEFORE} → ${JL_AFTER}）" >&2; exit 1; }
echo "   jniLibs 整树指纹未变: $JL_AFTER"
OUTSIDE="$(cd "$ROOT" && git status --porcelain -- "$STAR" | grep -vE 'Android_fsald\.mk|Games/Fsald' || true)"
[ -z "$OUTSIDE" ] || { echo "ERROR: 共享树出现白名单外改动:" >&2; echo "$OUTSIDE" >&2; exit 1; }
echo "   共享树白名单外改动: 无"
echo "OK: $SO"
