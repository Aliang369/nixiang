#!/usr/bin/env bash
# 无限升级 13.101 / vc1650 星光版（wxsj）经验倍率 1-1000
# Windows 重编 libstarry_magic.so：只改 native 菜单上限，不重做 IL 载荷。
# 入口： bash 04_scripts/无限升级/wxsj_exp1000_build_win_20261225.sh
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
LINK="$NIXIANG/starry_link"
[[ -d "$LINK/app/src/main/jni" ]] || { echo "ERROR: missing ASCII junction $LINK -> mod菜单/starry-mod-menu"; exit 1; }
JNI="$LINK/app/src/main/jni"
NDK="${ANDROID_NDK_HOME:-C:/Users/Administrator/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[[ -f "$NDK/ndk-build.cmd" ]] || { echo "ERROR: ndk-build.cmd missing at $NDK"; exit 1; }
PRE="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin"
OBJCOPY="$PRE/llvm-objcopy.exe"
[[ -x "$OBJCOPY" ]] || { echo "ERROR: objcopy missing $OBJCOPY"; exit 1; }

BUILD="${WXSJ_EXP1000_BUILD:-$NIXIANG/13_scratch/wxsj_exp1000}"
OBJ="$BUILD/obj"
LIBS="$BUILD/libs"
rm -rf "$OBJ" "$LIBS"
mkdir -p "$OBJ" "$LIBS"

MK="$JNI/Android_wxsj_legacy.mk"
[[ -f "$MK" ]] || { echo "ERROR: missing $MK"; exit 1; }
grep -qE '^[[:space:]]*LOCAL_CFLAGS[[:space:]]*\+=[[:space:]]*.*-DSTARRY_GAME_WXSJ' "$MK" || { echo "ERROR: mk not activating STARRY_GAME_WXSJ"; exit 1; }
grep -qE '^[[:space:]]*LOCAL_SRC_FILES[[:space:]]*:=.*WxsjMod\.cpp' "$MK" || { echo "ERROR: mk missing WxsjMod.cpp"; exit 1; }
if grep -qE '^[[:space:]]*LOCAL_CFLAGS[[:space:]]*\+=[[:space:]]*.*-DWXSJ_DIAG_DUMP=1' "$MK"; then echo "ERROR: DIAG flag on"; exit 1; fi

echo "[1/3] 重建内嵌 DLL 静态库（hf2..hf7）"
for v in 2 3 4 5 6 7; do
  bin="$JNI/targetfuntional_dll_hotfix$v.bin"
  [[ -f "$bin" ]] || { echo "ERROR: missing $bin"; exit 1; }
  cp -f "$bin" "$JNI/Games/wxsj_hf$v"
  ( cd "$JNI/Games" && "$OBJCOPY" -I binary -O elf64-littleaarch64 -B aarch64 "wxsj_hf$v" "WxsjPatchedDll_hf$v.a" )
  rm -f "$JNI/Games/wxsj_hf$v"
  "$OBJCOPY" -O binary --only-section=.data "$JNI/Games/WxsjPatchedDll_hf$v.a" "$BUILD/check_hf$v.bin"
  cmp -s "$BUILD/check_hf$v.bin" "$bin" || { echo "ERROR: static lib hf$v .data != bin"; exit 1; }
  echo "  hf$v ok ($(wc -c < "$bin" | tr -d ' ') B)"
done

echo "[2/3] ndk-build.cmd Android_wxsj_legacy.mk"
"$NDK/ndk-build.cmd" -C "$JNI" \
  NDK_PROJECT_PATH="../.." APP_BUILD_SCRIPT="./Android_wxsj_legacy.mk" \
  NDK_APPLICATION_MK="./Application.mk" APP_ABI=arm64-v8a \
  NDK_OUT="$OBJ" NDK_LIBS_OUT="$LIBS" -j"${NUMBER_OF_PROCESSORS:-8}" \
  >"$BUILD/ndk.log" 2>&1 || { echo "ERROR: ndk-build failed"; tail -40 "$BUILD/ndk.log"; exit 1; }
SO="$LIBS/arm64-v8a/libstarry_magic.so"
[[ -f "$SO" ]] || { echo "ERROR: no output so $SO"; tail -30 "$BUILD/ndk.log"; exit 1; }
cp -f "$SO" "$BUILD/libstarry_magic.so"
echo "  built: $(wc -c < "$SO" | tr -d ' ') B  md5=$(md5sum "$SO" | awk '{print $1}')"

echo "[3/3] so 静态断言"
python - "$SO" "$JNI" <<'PY'
import sys
so = open(sys.argv[1], 'rb').read()
jni = sys.argv[2]
must = [
    'Slider_经验倍率:1:1000', 'Category_战斗', 'Toggle_无敌', 'Toggle_秒杀',
    'Category_功能', 'Toggle_免广告', 'Toggle_物品不减', 'Toggle_技能免费升级',
    'Toggle_广告奖励翻倍', 'Toggle_物品翻倍', 'Toggle_无限挑战秘境',
    'Toggle_皮肤全解锁', 'Toggle_功能全解锁', '[Wxsj]', 'targetfuntional', 'exp_multi',
]
for s in must:
    if (s + '\0').encode('utf-8') not in so and s.encode('utf-8') not in so:
        raise SystemExit('MISSING string: ' + s)
old = 'Slider_经验倍率:1:10\0'.encode('utf-8')
if old in so:
    raise SystemExit('OLD string still present')
if b'DIAG dumped' in so:
    raise SystemExit('DIAG string present')
for v in range(2, 8):
    dll = open(f'{jni}/targetfuntional_dll_hotfix{v}.bin', 'rb').read()
    if dll not in so:
        raise SystemExit(f'embedded dll hf{v} missing')
    print(f'  in-so hf{v}: {len(dll)} B OK')
print('  strings OK: 1-1000 present, old 1-10 absent, all menu items present')
PY
echo "done: $SO"
