#!/usr/bin/env bash
# 遗弃之地 (com.hortor.yqzd 0.1.70) — 星光 so 构建（mac/linux）
set -euo pipefail
SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
STARRY="$NIXIANG/mod菜单/starry-mod-menu"
JNI="$STARRY/app/src/main/jni"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}"
SO="$STARRY/libs_yqzd/arm64-v8a/libstarry_magic.so"

[ -x "$NDK/ndk-build" ] || { echo "✗ NDK 不存在: $NDK"; exit 2; }
mkdir -p "$STARRY/obj_yqzd" "$STARRY/libs_yqzd"
cd "$JNI"
"$NDK/ndk-build" NDK_PROJECT_PATH=../.. \
  APP_BUILD_SCRIPT=./Android_yqzd.mk \
  NDK_APPLICATION_MK=./Application_yqzd.mk \
  NDK_OUT="$STARRY/obj_yqzd" NDK_LIBS_OUT="$STARRY/libs_yqzd" \
  APP_ABI="arm64-v8a" -j"$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"

[ -f "$SO" ] || { echo "✗ 产物缺失"; exit 1; }
echo "── so: $SO ($(stat -f%z "$SO") B)"
echo -n "yqzd 标签: "; LC_ALL=C grep -ac 'yqzd' "$SO" || true
echo -n "无敌: "; LC_ALL=C grep -ac 'Toggle_无敌' "$SO" || true
echo -n "伤害滑块: "; LC_ALL=C grep -ac 'Slider_伤害倍率' "$SO" || true
echo -n "免广告: "; LC_ALL=C grep -ac 'Toggle_免广告' "$SO" || true
