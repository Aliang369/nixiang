#!/usr/bin/env bash
# ================================================================
#  雷霆战机 (com.a5game.ltzj.jj) — 菜单 release dex 构建（mac 版，ASCII 暂存）
#
#  口径（2026-12-01 用户：本地 mod 菜单源码换成社区账号版，只换载荷）：
#   1) 仓库路径含中文（mod菜单）⇒ 在 13_scratch/ltzj_stage/menu 下构建
#      （纯 ASCII、**在工作区内**，收尾能清掉）
#   2) 仓库 local.properties 是 mac 路径但可能被同步覆盖 ⇒ 暂存副本里删掉它 +
#      显式设 ANDROID_HOME，**不手写 sdk.dir**
#   3) gradle 必须 </dev/null：daemon 持管道会让调用方挂住
#   4) --offline：本机 ~/.gradle 已有 gradle-8.13 ＋ 依赖缓存，禁联网拖慢
#
#  用法: bash 04_scripts/雷霆战机/ltzj_menu_dex.sh
#  产物: 13_scratch/ltzj_stage/menu-release.apk（只取其中 classes.dex 作 starry.dex）
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
SRC="$NIXIANG/mod菜单/starry-mod-menu"
STAGE_ROOT="$NIXIANG/13_scratch/ltzj_stage"
STAGE="$STAGE_ROOT/menu"
OUT_APK="$STAGE_ROOT/menu-release.apk"

SDK=""
for cand in "${ANDROID_HOME:-}" "$HOME/Library/Android/sdk" "$NIXIANG/01_tools/android-sdk"; do
  [ -n "$cand" ] && [ -d "$cand/platforms" ] && { SDK="$cand"; break; }
done
[ -n "$SDK" ] || { echo "ERROR: 找不到带 platforms/ 的 Android SDK" >&2; exit 1; }
[ -f "$SRC/gradlew" ] || { echo "ERROR: 缺 $SRC/gradlew" >&2; exit 1; }

export JAVA_HOME="${JAVA_HOME:-$(/usr/libexec/java_home -v 17 2>/dev/null || true)}"

echo "[menu] stage = $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp -a "$SRC/app" "$SRC/gradle" "$SRC/gradlew" "$SRC/gradlew.bat" \
      "$SRC/settings.gradle" "$SRC/build.gradle" "$SRC/gradle.properties" "$STAGE"/
rm -f "$STAGE/local.properties"
# 菜单 apk 自身的 native 载荷与本次 dex 无关，避免把大文件搬进暂存
rm -rf "$STAGE/app/libs"

export ANDROID_HOME="$SDK"
export ANDROID_SDK_ROOT="$SDK"
echo "[menu] ANDROID_HOME = $ANDROID_HOME"

cd "$STAGE"
# macOS 无 GNU timeout（preflight R5）⇒ 后台任务 + 轮询，900s 上限
bash gradlew assembleRelease --offline --no-daemon --console=plain \
  </dev/null > "$STAGE_ROOT/menu_build.log" 2>&1 &
GPID=$!
DEADLINE=$(( $(date +%s) + 900 ))
while kill -0 "$GPID" 2>/dev/null; do
  if [ "$(date +%s)" -gt "$DEADLINE" ]; then
    kill -9 "$GPID" 2>/dev/null || true
    echo "ERROR: gradle 超过 900s，已终止；日志：$STAGE_ROOT/menu_build.log" >&2
    tail -30 "$STAGE_ROOT/menu_build.log" >&2
    exit 1
  fi
  sleep 5
done
wait "$GPID" || { echo "ERROR: gradle 失败，日志：$STAGE_ROOT/menu_build.log" >&2; tail -30 "$STAGE_ROOT/menu_build.log" >&2; exit 1; }

APK="$STAGE/app/build/outputs/apk/release/app-release.apk"
[ -f "$APK" ] || { echo "ERROR: 未产出 $APK" >&2; exit 1; }
cp -f "$APK" "$OUT_APK"

python3 - "$OUT_APK" <<'PY'
import sys, zipfile
apk = sys.argv[1]
want = (b'com/starry/magic/StarryApp',
        b'com/starry/magic/StarryInitProvider',
        b'com/starry/magic/menu/MenuService',
        b'com/starry/magic/cocos/CocosJsBridge',
        b'com/starry/magic/boot/CargoBoot')
with zipfile.ZipFile(apk) as z:
    names = [n for n in z.namelist() if n.startswith('classes') and n.endswith('.dex')]
    blob = b''.join(z.read(n) for n in names)
    missing = [w.decode() for w in want if w not in blob]
    print('[menu] dex: %s  sizes=%s' % (', '.join(names), [len(z.read(n)) for n in names]))
    if missing:
        raise SystemExit('ERROR: 菜单 dex 缺类: ' + ', '.join(missing))
print('[menu] 断言通过: StarryApp/StarryInitProvider/MenuService/CocosJsBridge/CargoBoot 均在')
PY

echo "[menu] done -> $OUT_APK ($(wc -c <"$OUT_APK" | tr -d ' ') B)"
