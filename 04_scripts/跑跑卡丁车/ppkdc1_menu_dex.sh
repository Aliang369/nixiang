#!/usr/bin/env bash
# ================================================================
#  跑跑卡丁车 1.48.2 定制版（ppkdc1）— 菜单框架 dex 构建
#  （ASCII 暂存，工作区内；照 04_scripts/蓝色星原/lsxyly_menu_dex.sh）
#
#  产出：13_scratch/ppkdc1_stage/runtime_framework.dex（取自 release APK 的 classes.dex）
#  判据：dex 含 CargoBoot / MenuService / ModBridge / StarryNativeLoad 四个入口类
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
SRC="$NIXIANG/mod菜单/starry-mod-menu"
STAGE_ROOT="$NIXIANG/13_scratch/ppkdc1_stage"
STAGE="$STAGE_ROOT/menu"
OUT_APK="$STAGE_ROOT/menu-release.apk"
OUT_DEX="$STAGE_ROOT/runtime_framework.dex"

SDK=""
for cand in "${ANDROID_HOME:-}" \
            "$(cygpath -u "${LOCALAPPDATA:-}" 2>/dev/null)/Android/Sdk" \
            "$(cygpath -u "${HOME:-/c/Users/Administrator}" 2>/dev/null)/AppData/Local/Android/Sdk" \
            "$NIXIANG/01_tools/android-sdk"; do
  [ -n "$cand" ] && [ -d "$cand/platforms" ] && { SDK="$cand"; break; }
done
[ -n "$SDK" ] || { echo "ERROR: 找不到带 platforms/ 的 Android SDK（设 ANDROID_HOME 或检查 01_tools/android-sdk）" >&2; exit 1; }
[ -f "$SRC/gradlew" ] || { echo "ERROR: 缺 $SRC/gradlew" >&2; exit 1; }

echo "[menu] stage = $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp -a "$SRC/app" "$SRC/gradle" "$SRC/gradlew" "$SRC/gradlew.bat" \
      "$SRC/settings.gradle" "$SRC/build.gradle" "$SRC/gradle.properties" "$STAGE"/
rm -f "$STAGE/local.properties"          # mac 路径：移走，不写 sdk.dir

ANDROID_HOME="$(cygpath -m "$SDK" 2>/dev/null || echo "$SDK")"
export ANDROID_HOME
export ANDROID_SDK_ROOT="$ANDROID_HOME"
echo "[menu] ANDROID_HOME = $ANDROID_HOME"

cd "$STAGE"
timeout 900 sh gradlew assembleRelease --offline --no-daemon --console=plain \
  </dev/null > "$STAGE_ROOT/menu_build.log" 2>&1 \
  || { echo "ERROR: gradle 失败，日志：$STAGE_ROOT/menu_build.log" >&2; tail -30 "$STAGE_ROOT/menu_build.log" >&2; exit 1; }

APK="$STAGE/app/build/outputs/apk/release/app-release.apk"
[ -f "$APK" ] || { echo "ERROR: 未产出 $APK" >&2; exit 1; }
cp -f "$APK" "$OUT_APK"

python - "$OUT_APK" "$OUT_DEX" <<'PY'
import sys, zipfile, hashlib
apk, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk) as z:
    blob = z.read("classes.dex")
    missing = [k for k in (b'com/starry/magic/boot/CargoBoot',
                           b'com/starry/magic/menu/MenuService',
                           b'com/starry/magic/bridge/ModBridge',
                           b'com/starry/magic/ota/StarryNativeLoad') if k not in blob]
    if missing:
        raise SystemExit("ERROR: 框架 dex 缺类: " + ", ".join(m.decode() for m in missing))
    open(out, "wb").write(blob)
    print("[menu] classes.dex = %d B sha256=%s" % (len(blob), hashlib.sha256(blob).hexdigest()))
PY

echo "[menu] done -> $OUT_DEX ($(wc -c <"$OUT_DEX" | tr -d ' ') B)"
