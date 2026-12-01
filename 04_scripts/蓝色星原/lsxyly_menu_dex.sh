#!/usr/bin/env bash
# ================================================================
#  蓝色星原 (com.manjuu.promilia) — 菜单 release dex 构建（ASCII 暂存，工作区内）
#
#  为什么这么写（stages.md §Windows 中文路径硬规则 ②）：
#   1) 仓库路径含中文（mod菜单）→ gradle/AGP 处理中文绝对路径不可靠
#      ⇒ 在 13_scratch/<tag>_stage/menu 下构建（纯 ASCII、**在工作区内**，收尾能清掉）
#   2) 仓库 local.properties 是 mac 路径且被同步过来 ⇒ 暂存副本里**删掉它** + 设 ANDROID_HOME，
#      **不手写 sdk.dir**（转义易错，实测写空值 gradle 直接 FAIL）
#   3) gradle 必须 </dev/null：daemon 持管道会让调用方挂满 10 分钟
#
#  用法: bash 04_scripts/蓝色星原/lsxyly_menu_dex.sh
#  产物: 13_scratch/lsxyly_stage/menu-release.apk（只取其中的 com/starry dex）
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
SRC="$NIXIANG/mod菜单/starry-mod-menu"
STAGE_ROOT="$NIXIANG/13_scratch/lsxyly_stage"
STAGE="$STAGE_ROOT/menu"
OUT_APK="$STAGE_ROOT/menu-release.apk"

# SDK 解析顺序：$ANDROID_HOME → %LOCALAPPDATA%/Android/Sdk → 仓库 01_tools/android-sdk
# 判据：必须有 platforms/ 目录（仓库那份只有 build-tools+ndk，不能当 SDK 用）
SDK=""
# 非交互 shell（自动化调用）常没有 LOCALAPPDATA ⇒ 追加 $HOME 兜底，避免"找不到 SDK"每日复现
for cand in "${ANDROID_HOME:-}" \
            "$(cygpath -u "${LOCALAPPDATA:-}" 2>/dev/null)/Android/Sdk" \
            "$(cygpath -u "${HOME:-/c/Users/Administrator}" 2>/dev/null)/AppData/Local/Android/Sdk" \
            "$NIXIANG/01_tools/android-sdk"; do
  [ -n "$cand" ] && [ -d "$cand/platforms" ] && { SDK="$cand"; break; }
done
[ -n "$SDK" ] || { echo "ERROR: 找不到带 platforms/ 的 Android SDK（试过 \$ANDROID_HOME / %LOCALAPPDATA%/Android/Sdk / 01_tools）" >&2; exit 1; }
[ -f "$SRC/gradlew" ] || { echo "ERROR: 缺 $SRC/gradlew" >&2; exit 1; }

echo "[menu] stage = $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp -a "$SRC/app" "$SRC/gradle" "$SRC/gradlew" "$SRC/gradlew.bat" \
      "$SRC/settings.gradle" "$SRC/build.gradle" "$SRC/gradle.properties" "$STAGE"/
rm -f "$STAGE/local.properties"          # mac 路径：移走，不写 sdk.dir

export ANDROID_HOME; ANDROID_HOME="$(cygpath -m "$SDK" 2>/dev/null || echo "$SDK")"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
echo "[menu] ANDROID_HOME = $ANDROID_HOME"

cd "$STAGE"
timeout 900 sh gradlew assembleRelease --offline --no-daemon --console=plain \
  </dev/null > "$STAGE_ROOT/menu_build.log" 2>&1 \
  || { echo "ERROR: gradle 失败，日志：$STAGE_ROOT/menu_build.log" >&2; tail -20 "$STAGE_ROOT/menu_build.log" >&2; exit 1; }

APK="$STAGE/app/build/outputs/apk/release/app-release.apk"
[ -f "$APK" ] || { echo "ERROR: 未产出 $APK" >&2; exit 1; }
cp -f "$APK" "$OUT_APK"

# 判据：dex 里必须有框架入口类（按字节断言，不用 grep 中文）
python - "$OUT_APK" <<'PY'
import sys, zipfile
apk = sys.argv[1]
with zipfile.ZipFile(apk) as z:
    names = [n for n in z.namelist() if n.startswith('classes') and n.endswith('.dex')]
    blob = b''.join(z.read(n) for n in names)
    missing = [k for k in (b'com/starry/magic/StarryApp',
                           b'com/starry/magic/StarryInitProvider',
                           b'com/starry/magic/boot/StarryInitProvider',
                           b'com/starry/magic/menu/MenuService') if k not in blob]
    if missing:
        raise SystemExit('ERROR: 菜单 dex 缺类: ' + ', '.join(m.decode() for m in missing))
    print('[menu] dex 断言通过: %d 个 dex, StarryApp/StarryInitProvider/MenuService 均在' % len(names))
PY

echo "[menu] done -> $OUT_APK ($(wc -c <"$OUT_APK" | tr -d ' ') B)"
