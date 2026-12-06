#!/usr/bin/env bash
# 跑跑卡丁车（ppkdc）— 编译星光 native so 并同步 jniLibs
# 用法：bash 04_scripts/跑跑卡丁车/ppkdc_build_so.sh [arm64-v8a]
#
# STL 静态链（2026-12-06，照蓝原 lsxyly_build_so.sh）：
#   本包走「签名块载荷 → 解到 code_cache → System.load 绝对路径」，
#   进程里没有 libc++_shared.so（原包 lib/ 无该条目，ACE 也不许新增）。
#   so 若 NEEDED libc++_shared.so ⇒ dlopen 找不到依赖直接失败
#   （实测症状：MenuService 已起、so 不在 maps、ModBridge native 全 UnsatisfiedLinkError）。
#   ⇒ 私有 Application_ppkdc.mk（APP_STL=c++_static），并由下面 NEEDED 断言兜底。
set -euo pipefail

NIXIANG="${NIXIANG:-$(cd "$(dirname "$0")/../.." && pwd)}"
STARRY="$NIXIANG/mod菜单/starry-mod-menu"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}"
ABI="${1:-arm64-v8a}"
TAG="Ppkdc"
GID="ppkdc"
APP_MK="./Application_ppkdc.mk"

[[ -x "$NDK/ndk-build" ]] || { echo "ERROR: ndk-build missing ($NDK)"; exit 1; }

cd "$STARRY/app/src/main/jni"
[[ -f "$APP_MK" ]] || { echo "ERROR: missing $APP_MK"; exit 1; }
"$NDK/ndk-build" NDK_PROJECT_PATH=../.. \
  APP_BUILD_SCRIPT=./Android_ppkdc.mk \
  NDK_APPLICATION_MK="$APP_MK" \
  APP_ABI="$ABI" \
  NDK_OUT="$STARRY/obj_ppkdc" \
  NDK_LIBS_OUT="$STARRY/libs_ppkdc" -j8

SO="$STARRY/libs_ppkdc/$ABI/libstarry_magic.so"
[[ -f "$SO" ]] || { echo "ERROR: missing $SO"; exit 1; }
LC_ALL=C grep -aq "\[$TAG\]" "$SO" || { echo "ERROR: so 缺 [$TAG]"; exit 1; }
LC_ALL=C grep -aq "$GID" "$SO" || { echo "ERROR: so 缺 game_id=$GID"; exit 1; }
if llvm-nm -D --undefined-only "$SO" 2>/dev/null | grep -q emutls; then
  echo "ERROR: undefined __emutls_get_address"; exit 1
fi

# ---- 载荷可加载性硬断言：不得 NEEDED libc++_shared.so（进程里没有提供者） ----
READELF="$NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-readelf"
if [[ -x "$READELF" ]]; then
  NEEDED="$("$READELF" -d "$SO" | sed -n 's/.*Shared library: \[\(.*\)\].*/\1/p')"
  echo "[check] NEEDED: $(echo "$NEEDED" | tr '\n' ' ')"
  if echo "$NEEDED" | grep -qx 'libc++_shared.so'; then
    echo "ERROR: so 仍依赖 libc++_shared.so —— APP_STL 未生效（检查 ${APP_MK}）"; exit 1
  fi
fi

for d in app/src/main/jniLibs/"$ABI" app/src/main/libs/"$ABI" app/libs/"$ABI"; do
  mkdir -p "$STARRY/$d"
  cp -f "$SO" "$STARRY/$d/libstarry_magic.so"
done

echo "OK: $SO ($(stat -f%z "$SO") B) tag=[$TAG] game_id=$GID"
